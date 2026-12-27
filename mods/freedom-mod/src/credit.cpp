#include "credit.h"

#include "derive.h"
#include "env.h"
#include "logic.h"

#include <chusan/glue.h>

#include <windows.h>

#include <cstdint>
#include <cstring>

namespace fm::credit {

namespace {

constexpr DWORD kListWindowMs = 250;   // the song list polls every frame; "alive" = polled within this
constexpr DWORD kSettleMs = 600;       // let the game close the list and open the confirm menu
constexpr DWORD kTimeoutMs = 8000;     // give up on the game's own ending

// The game's memory layout, all read from the game's own code at load.
struct Layout {
    derive::Machine machine;           // earth::StateMachine<T> fields and slots
    unsigned tick_slot = 0;
    std::uint32_t list_impl = 0;       // song list object -> Impl
    std::uint32_t list_decided = 0;    // Impl byte: a song was decided
    std::uint32_t sub_impl = 0;        // confirm menu object -> Impl
    std::uint32_t sub_has_answer = 0;  // Impl byte: the menu has an answer
    std::uint32_t sub_answer = 0;      // Impl int: the answer
    int start_answer = 0;              // the answer the game treats as "start"
    std::uintptr_t list_hook = 0;      // RVA of the `call getter` we hook
    std::uintptr_t sub_hook = 0;
    int list_owner_reg = -1;           // register holding PlaySelect at the list hook
    std::uint32_t list_owner_off = 0;  // PlaySelect field holding the song list
    std::uintptr_t stop_preview = 0;   // __thiscall(PlaySelectObject): preview stopped for good
    unsigned reset_slot = 0;           // PlaySelectObject virtual: reset the object
};
Layout g_lay;

constexpr std::uint32_t kOwnerScanFields = 0x100;  // PlaySelect fields searched for the select object

// Sessions (dan = course, online battle), all read from the game's code (derive.h).
struct Gate {
    const char* name = "";
    std::uint8_t* branch = nullptr;    // `jb` of the "already played -> not allowed" check
    bool patched = false;
};

struct DanLayout {
    std::uintptr_t global = 0;         // -> game-state object
    std::uint32_t data_off = 0;        // game-state object -> credit data
    std::uint32_t played_off = 0;      // credit data: tracks played
    std::uint32_t mode_off = 0;        // credit data: play mode
    int normal_mode = 0;
    logic::SessionMode modes[2] = {};  // {mode, Play state that starts it}: dan, online battle
    int mode_count = 0;
    Gate gates[2];
};
DanLayout g_dan_lay;
bool g_dan_on = false;
int g_max_tracks = 0;
logic::Dan g_dan;

std::uintptr_t g_vtable = 0;           // projGame::Play
std::uintptr_t g_select_obj_vtable = 0;  // projView::PlaySelectObject
std::uint32_t g_select_obj = 0;        // its instance, found when the exit starts
volatile LONG g_exit_requested = 0;
volatile LONG g_list_poll = 0;         // tick count of the song list's last poll
logic::Tracker g_tracker;
logic::ExitFlow g_flow;

DWORD Now() { return GetTickCount(); }

bool ReadBytes(std::uintptr_t va, void* out, std::size_t n) {
    return api->read_memory(reinterpret_cast<const void*>(va), out, n);
}

bool ReadU32(std::uintptr_t va, std::uint32_t& out) { return ReadBytes(va, &out, 4); }

bool WriteBytes(std::uintptr_t va, const void* data, std::size_t n) {
    return api->write_memory(reinterpret_cast<void*>(va), static_cast<const std::uint8_t*>(data), n);
}

bool ReadInt(void* base, std::uint32_t offset, int& out) {
    return base && ReadBytes(reinterpret_cast<std::uintptr_t>(base) + offset, &out, sizeof(out));
}

bool WriteInt(void* base, std::uint32_t offset, int value) {
    return base && WriteBytes(reinterpret_cast<std::uintptr_t>(base) + offset, &value, sizeof(value));
}

// The tick (Play slot) does the real transition when the requested-next-state
// field is >= 0: terminate the current state, copy it, run initFunc.
bool RequestNextState(void* self, int state) { return WriteInt(self, g_lay.machine.next_off, state); }

std::uintptr_t FollowJumps(std::uintptr_t va) {
    for (int i = 0; i < 8; ++i) {
        std::uint8_t op = 0;
        std::int32_t rel = 0;
        if (!ReadBytes(va, &op, 1) || op != 0xE9 || !ReadBytes(va + 1, &rel, 4)) return va;
        va = va + 5 + static_cast<std::uintptr_t>(rel);
    }
    return va;
}

std::uintptr_t CallTarget(std::uintptr_t call_va) {
    std::int32_t rel = 0;
    if (!ReadBytes(call_va + 1, &rel, 4)) return 0;
    return FollowJumps(call_va + 5 + static_cast<std::uintptr_t>(rel));
}

// Exactly one match, or nothing.
std::uintptr_t ScanUnique(const char* what, const char* pattern) {
    const std::uintptr_t rva = api->scan_pattern(kModName, pattern, 0);
    if (!rva) {
        Log("%s: signature not found", what);
        return 0;
    }
    if (api->scan_pattern(kModName, pattern, rva + 1)) {
        Log("%s: signature is ambiguous", what);
        return 0;
    }
    return api->get_module_base() + rva;
}

// The state machine's fields and slots come from its tick: among the vtable
// slots exactly one must have the tick's shape.
bool DeriveMachine(std::uintptr_t vtable) {
    int found = 0;
    for (unsigned slot = 0; slot < 12; ++slot) {
        std::uint32_t fn = 0;
        if (!ReadU32(vtable + slot * 4, fn) || !fn) continue;
        std::uint8_t code[derive::kTickLength] = {};
        if (!ReadBytes(FollowJumps(fn), code, sizeof(code))) continue;
        derive::Machine m;
        if (!derive::ParseTick(code, sizeof(code), m)) continue;
        g_lay.machine = m;
        g_lay.tick_slot = slot;
        ++found;
    }
    if (found != 1) {
        Log("state machine tick: %d candidates in the vtable (expected 1)", found);
        return false;
    }
    return true;
}

bool DeriveList() {
    const std::uintptr_t site = ScanUnique("song list", derive::kListSitePattern);
    if (!site) return false;
    std::uint8_t getter[10] = {};
    derive::FlagGetter g;
    const std::uintptr_t fn = CallTarget(site + derive::kListSiteCall);
    if (!fn || !ReadBytes(fn, getter, sizeof(getter)) || !derive::ParseFlagGetter(getter, sizeof(getter), g)) {
        Log("song list: 'decided' getter has an unexpected shape");
        return false;
    }
    std::uint8_t load[3] = {};
    if (!ReadBytes(site, load, sizeof(load)) ||
        !derive::ParseLoadEcx(load, sizeof(load), g_lay.list_owner_reg, g_lay.list_owner_off)) {
        Log("song list: owner load has an unexpected shape");
        return false;
    }
    g_lay.list_impl = g.impl_off;
    g_lay.list_decided = g.flag_off;
    g_lay.list_hook = site + derive::kListSiteCall - api->get_module_base();
    return true;
}

// What PlayMusic does to the song-select object, which the exit must do
// itself since it skips PlayMusic.
bool DeriveCleanup() {
    const std::uintptr_t stop = ScanUnique("preview stop", derive::kStopSitePattern);
    const std::uintptr_t reset = ScanUnique("select reset", derive::kResetSitePattern);
    if (!stop || !reset) return false;
    std::uint8_t stop_site[derive::kStopSiteLength] = {}, reset_site[derive::kResetSiteLength] = {}, body[16] = {};
    std::uint32_t stop_obj = 0, reset_obj = 0;
    const std::uintptr_t fn = CallTarget(stop + derive::kStopSiteCall);
    if (!ReadBytes(stop, stop_site, sizeof(stop_site)) || !derive::ParseStopSite(stop_site, sizeof(stop_site), stop_obj) ||
        !ReadBytes(reset, reset_site, sizeof(reset_site)) ||
        !derive::ParseResetSite(reset_site, sizeof(reset_site), reset_obj, g_lay.reset_slot) || !fn ||
        !ReadBytes(fn, body, sizeof(body)) || !derive::IsStopBody(body, sizeof(body)) || stop_obj != reset_obj) {
        Log("song select cleanup: PlayMusic's code has an unexpected shape");
        return false;
    }
    g_lay.stop_preview = fn;
    return true;
}

const char* SessionName(int mode) {
    for (int i = 0; i < g_dan_lay.mode_count; ++i) {
        if (g_dan_lay.modes[i].mode == mode) return g_dan_lay.gates[i].name;
    }
    return "session";
}

// want_dan / want_battle: which sessions to enable (config).
bool DeriveSessions(bool want_dan, bool want_battle) {
    const std::uintptr_t site = ScanUnique("play mode", derive::kModeSitePattern);
    if (!site) return false;
    std::uint8_t site_code[derive::kModeSiteLength] = {}, np[11] = {}, cp[11] = {}, bp[11] = {};
    derive::ModeSite s;
    derive::ModePred normal, course, battle;
    const std::uintptr_t np_fn = CallTarget(site + derive::kModeSiteNormalCall);
    const std::uintptr_t cp_fn = CallTarget(site + derive::kModeSiteCourseCall);
    const std::uintptr_t bp_fn = CallTarget(site + derive::kModeSiteBattleCall);
    if (!ReadBytes(site, site_code, sizeof(site_code)) ||
        !derive::ParseModeSite(site_code, sizeof(site_code), g_lay.machine.next_off, s) || !np_fn || !cp_fn ||
        !bp_fn || !ReadBytes(np_fn, np, sizeof(np)) || !derive::ParseModePred(np, sizeof(np), normal) ||
        !ReadBytes(cp_fn, cp, sizeof(cp)) || !derive::ParseModePred(cp, sizeof(cp), course) ||
        !ReadBytes(bp_fn, bp, sizeof(bp)) || !derive::ParseModePred(bp, sizeof(bp), battle) ||
        normal.data_off != course.data_off || normal.mode_off != course.mode_off ||
        normal.data_off != battle.data_off || normal.mode_off != battle.mode_off || normal.value == course.value ||
        normal.value == battle.value || course.value == battle.value) {
        Log("sessions: play mode code has an unexpected shape");
        return false;
    }
    g_dan_lay.global = s.global;
    g_dan_lay.data_off = normal.data_off;
    g_dan_lay.mode_off = normal.mode_off;
    g_dan_lay.normal_mode = normal.value;

    struct Wanted {
        bool on;
        const char* name;
        const char* pattern;
        bool (*parse)(const std::uint8_t*, std::size_t, derive::Gate&);
        std::size_t length;
        int mode;
        int state;
    } wanted[2] = {
        {want_dan, "dan", derive::kGatePattern, &derive::ParseGate, derive::kGateLength, course.value, s.course_state},
        {want_battle, "online battle", derive::kBattleGatePattern, &derive::ParseBattleGate,
         derive::kBattleGateLength, battle.value, s.battle_state},
    };
    for (const Wanted& w : wanted) {
        if (!w.on) {
            Log("%s: off in the config", w.name);
            continue;
        }
        const std::uintptr_t gate = ScanUnique(w.name, w.pattern);
        std::uint8_t code[32] = {};
        derive::Gate g;
        if (!gate || !ReadBytes(gate, code, w.length) || !w.parse(code, w.length, g)) {
            Log("%s: entry check not recognised - stays first-track only", w.name);
            continue;
        }
        if (g_dan_lay.played_off && g_dan_lay.played_off != g.played_off) {
            Log("%s: entry check reads another field - skipped", w.name);
            continue;
        }
        g_dan_lay.played_off = g.played_off;
        const int i = g_dan_lay.mode_count++;
        g_dan_lay.modes[i] = {w.mode, w.state};
        g_dan_lay.gates[i].name = w.name;
        g_dan_lay.gates[i].branch = reinterpret_cast<std::uint8_t*>(gate + g.branch);
    }
    return g_dan_lay.mode_count > 0;
}

bool PatchCode(std::uint8_t* where, std::uint8_t value) {
    DWORD old = 0;
    if (!VirtualProtect(where, 1, PAGE_EXECUTE_READWRITE, &old)) return false;
    *where = value;
    VirtualProtect(where, 1, old, &old);
    FlushInstructionCache(GetCurrentProcess(), where, 1);
    return true;
}

constexpr std::uint8_t kJb = 0x72, kJmp = 0xEB;

// Credit data (game-state object -> data); 0 while unavailable.
std::uint32_t CreditData() {
    std::uint32_t obj = 0, data = 0;
    if (!ReadU32(g_dan_lay.global, obj) || !obj || !ReadU32(obj + g_dan_lay.data_off, data)) return 0;
    return data;
}

bool ReadCredit(int& played, int& mode) {
    const std::uint32_t data = CreditData();
    return data && ReadBytes(data + g_dan_lay.played_off, &played, 4) && ReadBytes(data + g_dan_lay.mode_off, &mode, 4);
}

bool WriteCreditInt(std::uint32_t offset, int value) {
    const std::uint32_t data = CreditData();
    return data && WriteBytes(data + offset, &value, 4);
}

void OnDanState(int state) {
    int played = 0, mode = 0;
    if (!ReadCredit(played, mode)) return;
    const logic::DanStep s = logic::OnDanState(g_dan, state, mode, played, g_dan_lay.modes, g_dan_lay.mode_count);
    if (!s.write_played) return;
    const bool ok = WriteCreditInt(g_dan_lay.played_off, s.played);
    if (g_dan.active) {
        Log("%s: started after %d track(s) - played count set to 0 for it %s", SessionName(g_dan.mode), g_dan.saved,
            ok ? "" : "(FAILED)");
    } else {
        Log("session left before it started - played count back to %d %s", s.played, ok ? "" : "(FAILED)");
    }
}

// Play tick: the game asks for the credit end after a session -> next play instead.
void OnDanTick(void* play) {
    int next = -1, played = 0, mode = 0;
    if (!g_dan.active || !ReadInt(play, g_lay.machine.next_off, next) || next < 0 || !ReadCredit(played, mode)) return;
    const char* name = SessionName(g_dan.mode);
    const logic::DanEnd e = logic::OnDanEndRequest(g_dan, g_tracker.last_state, next, played, g_max_tracks);
    if (!e.redirect) {
        if (!g_dan.active) Log("%s over, credit over too - normal end", name);
        return;
    }
    const bool ok = WriteCreditInt(g_dan_lay.played_off, e.played) &&
                    WriteCreditInt(g_dan_lay.mode_off, g_dan_lay.normal_mode) && RequestNextState(play, e.next);
    Log("%s over - back to song select instead of the credit end (Play %d -> %d, played %d) %s", name, next, e.next,
        e.played, ok ? "" : "FAILED");
}

std::uint32_t Register(const RegisterContext& ctx, int index) {
    switch (index) {
        case 0: return ctx.eax;
        case 1: return ctx.ecx;
        case 2: return ctx.edx;
        case 3: return ctx.ebx;
        case 5: return ctx.ebp;
        case 6: return ctx.esi;
        case 7: return ctx.edi;
    }
    return 0;
}

// PlaySelect's one field pointing to a projView::PlaySelectObject.
std::uint32_t FindSelectObject(const RegisterContext& ctx) {
    const std::uint32_t owner = Register(ctx, g_lay.list_owner_reg);
    std::uint32_t list = 0;
    if (!owner || !ReadU32(owner + g_lay.list_owner_off, list) || list != ctx.ecx) return 0;
    static std::uint32_t fields[kOwnerScanFields];
    if (!ReadBytes(owner, fields, sizeof(fields))) return 0;
    std::uint32_t off = 0;
    auto vtable_of = [](std::uint32_t p, std::uint32_t& vt) { return ReadU32(p, vt); };
    if (!derive::FindUniqueField(fields, kOwnerScanFields, static_cast<std::uint32_t>(g_select_obj_vtable), vtable_of,
                                 off)) {
        return 0;
    }
    return fields[off / 4];
}

bool CallStopPreview(std::uint32_t obj) {
    __try {
        using Fn = void(__fastcall*)(std::uint32_t, void*);
        reinterpret_cast<Fn>(g_lay.stop_preview)(obj, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CallReset(std::uint32_t obj) {
    __try {
        chusan::call_virtual<void>(g_select_obj_vtable, g_lay.reset_slot, reinterpret_cast<void*>(obj));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Same two calls PlayMusic makes on the select object (preview stop, reset).
void CleanUpSelect() {
    const std::uint32_t obj = g_select_obj;
    g_select_obj = 0;
    std::uint32_t vt = 0;
    if (!obj || !ReadU32(obj, vt) || vt != g_select_obj_vtable) {
        Log("song select cleanup skipped: select object not found");
        return;
    }
    const bool stopped = CallStopPreview(obj);
    const bool reset = CallReset(obj);
    Log("song select cleanup: preview %s, object reset %s", stopped ? "stopped" : "FAILED", reset ? "done" : "FAILED");
}

bool DeriveSubMenu() {
    const std::uintptr_t site = ScanUnique("confirm menu", derive::kSubSitePattern);
    if (!site) return false;
    std::uint8_t code[derive::kSubSiteLength] = {};
    int answer = 0;
    if (!ReadBytes(site, code, sizeof(code)) || !derive::ParseSubSite(code, sizeof(code), answer)) {
        Log("confirm menu: site has an unexpected shape");
        return false;
    }
    const std::uintptr_t has_fn = CallTarget(site + derive::kSubSiteHasAnswerCall);
    const std::uintptr_t ptr_fn = CallTarget(site + derive::kSubSiteAnswerPtrCall);
    if (!has_fn || !ptr_fn || has_fn != CallTarget(site + derive::kSubSiteHasAnswerAgain)) {
        Log("confirm menu: call targets are not the expected ones");
        return false;
    }
    std::uint8_t has_body[10] = {}, ptr_body[9] = {};
    derive::FlagGetter has;
    derive::AnswerGetter ptr;
    if (!ReadBytes(has_fn, has_body, sizeof(has_body)) || !derive::ParseFlagGetter(has_body, sizeof(has_body), has) ||
        !ReadBytes(ptr_fn, ptr_body, sizeof(ptr_body)) || !derive::ParseAnswerGetter(ptr_body, sizeof(ptr_body), ptr) ||
        has.impl_off != ptr.impl_off) {
        Log("confirm menu: getters have an unexpected shape");
        return false;
    }
    g_lay.sub_impl = has.impl_off;
    g_lay.sub_has_answer = has.flag_off;
    g_lay.sub_answer = ptr.answer_off;
    g_lay.start_answer = answer;
    g_lay.sub_hook = site + derive::kSubSiteHasAnswerCall - api->get_module_base();
    return true;
}

// Object -> Impl -> address of one of its fields.
bool ImplField(std::uint32_t object, std::uint32_t impl_off, std::uint32_t field, std::uintptr_t& out) {
    std::uint32_t impl = 0;
    if (!object || !ReadU32(object + impl_off, impl) || !impl) return false;
    out = impl + field;
    return true;
}

// Diagnostics: Play state entries (initFunc dispatcher); counts the tracks.
void OnPlayInit(RegisterContext& ctx, void*) {
    int state = -1;
    if (ReadInt(reinterpret_cast<void*>(ctx.ecx), g_lay.machine.state_off, state) && logic::OnState(g_tracker, state)) {
        Log("Play -> state %d (tracks played %d)", state, g_tracker.played);
        if (g_dan_on) OnDanState(state);
    }
}

// Runs each frame the song list is being browsed, just before the game asks it
// whether a song was decided.
void OnListPoll(RegisterContext& ctx, void*) {
    const DWORD now = Now();
    InterlockedExchange(&g_list_poll, static_cast<LONG>(now ? now : 1));
    if (!logic::OnListPoll(g_flow, now)) return;
    g_select_obj = FindSelectObject(ctx);
    if (!g_select_obj) Log("select object not found - preview and jacket may stay");
    std::uintptr_t flag = 0;
    const std::uint8_t decided = 1;
    if (ImplField(ctx.ecx, g_lay.list_impl, g_lay.list_decided, flag) && WriteBytes(flag, &decided, 1)) {
        Log("song list marked decided, the game closes it by itself");
    } else {
        Log("song list: could not mark it decided");
    }
}

// Runs each frame the confirm menu is active, just before the game asks it
// whether it has an answer.
void OnSubMenuPoll(RegisterContext& ctx, void*) {
    if (!logic::OnSubMenuPoll(g_flow, Now(), kSettleMs)) return;
    std::uintptr_t answer = 0, has = 0;
    const std::uint8_t yes = 1;
    const int start = g_lay.start_answer;
    if (ImplField(ctx.ecx, g_lay.sub_impl, g_lay.sub_answer, answer) &&
        ImplField(ctx.ecx, g_lay.sub_impl, g_lay.sub_has_answer, has) && WriteBytes(answer, &start, 4) &&
        WriteBytes(has, &yes, 1)) {
        Log("confirm menu answered 'start', the game runs its own ending");
    } else {
        Log("confirm menu: could not answer it");
    }
}

const char* PhaseName(logic::Phase p) {
    switch (p) {
        case logic::Phase::Idle: return "idle";
        case logic::Phase::Deciding: return "waiting for the song list";
        case logic::Phase::Closing: return "waiting for the confirm menu";
        case logic::Phase::Confirming: return "waiting for the game to finish";
    }
    return "?";
}

// While ending: the game's own ending finishes by asking Play for its next
// state (a track); we turn that request into the credit end.
void ContinueExit(void* play) {
    int next = -1;
    if (ReadInt(play, g_lay.machine.next_off, next) && next >= 0) {
        if (next != logic::kTotalResult) {
            RequestNextState(play, logic::kTotalResult);
            Log("song select ended by itself: Play -> %d redirected to %d", next, logic::kTotalResult);
        }
        CleanUpSelect();
        logic::Finish(g_flow);
        return;
    }
    if (logic::TimedOut(g_flow, Now(), kTimeoutMs)) {
        Log("the game did not finish song select by itself (%s) - leaving anyway", PhaseName(g_flow.phase));
        CleanUpSelect();
        RequestNextState(play, logic::kTotalResult);
        logic::Finish(g_flow);
    }
}

TickListener g_listener = nullptr;

void OnTick(RegisterContext& ctx, void*) {
    void* play = reinterpret_cast<void*>(ctx.ecx);
    if (g_dan_on) OnDanTick(play);
    if (g_flow.phase != logic::Phase::Idle) ContinueExit(play);

    const DWORD now = Now();
    const bool at_select = logic::ListAlive(static_cast<std::uint32_t>(g_list_poll), now, kListWindowMs);
    if (g_listener) g_listener(logic::CardArmed(at_select, g_tracker.played, g_flow.phase));
    if (!InterlockedExchange(&g_exit_requested, 0)) return;

    const logic::Exit verdict = logic::CanExit(at_select, g_tracker.played);
    if (verdict != logic::Exit::Ok) {
        Log("exit ignored: %s (tracks played %d)", logic::Why(verdict), g_tracker.played);
        return;
    }
    if (!logic::Begin(g_flow, now)) {
        Log("exit ignored: already ending");
        return;
    }
    Log("ending credit from song select after %d track(s)", g_tracker.played);
}

// Login/logout answers mark a credit boundary (same thread as the game
// loop in every capture; the count is a plain int read/written atomically).
void OnNetwork(const std::uint8_t*, std::uint32_t, const char* endpoint, void*) {
    if (!endpoint) return;
    if (std::strstr(endpoint, "GameLoginApi") || std::strstr(endpoint, "GameLogoutApi")) {
        logic::NewCredit(g_tracker);
        Log("credit boundary (%s): tracks played reset", std::strstr(endpoint, "Login") ? "login" : "logout");
    }
}

bool HookRva(std::uintptr_t rva, MidHookCallback cb) {
    return api->install_mid_hook(kModName, rva, cb, nullptr) != nullptr;
}

bool HookSlot(std::uintptr_t vtable, unsigned slot, MidHookCallback cb) {
    std::uint32_t fn = 0;
    if (!ReadU32(vtable + slot * 4, fn) || !fn) return false;
    return HookRva(fn - api->get_module_base(), cb);
}

} // namespace

bool Install(int max_tracks, bool dan, bool battle) {
    g_max_tracks = max_tracks;
    g_vtable = api->resolve_class_vtable("projGame::Play");
    if (!g_vtable) {
        Log("projGame::Play not found on this build");
        return false;
    }
    g_select_obj_vtable = api->resolve_class_vtable("projView::PlaySelectObject");
    if (!g_select_obj_vtable || !DeriveMachine(g_vtable) || !DeriveList() || !DeriveSubMenu() || !DeriveCleanup()) {
        Log("exit from song select unavailable on this build (layout not recognised)");
        return false;
    }
    Log("layout: Play state +0x%X next +0x%X, init slot %u, tick slot %u; song list Impl +0x%X decided +0x%X; "
        "confirm menu Impl +0x%X answer +0x%X has-answer +0x%X start=%d; cleanup reset slot %u",
        g_lay.machine.state_off, g_lay.machine.next_off, g_lay.machine.init_slot, g_lay.tick_slot, g_lay.list_impl,
        g_lay.list_decided, g_lay.sub_impl, g_lay.sub_answer, g_lay.sub_has_answer, g_lay.start_answer,
        g_lay.reset_slot);
    if (!HookSlot(g_vtable, g_lay.machine.init_slot, &OnPlayInit) || !HookSlot(g_vtable, g_lay.tick_slot, &OnTick) ||
        !HookRva(g_lay.list_hook, &OnListPoll) || !HookRva(g_lay.sub_hook, &OnSubMenuPoll)) {
        Log("hooks failed");
        return false;
    }
    if (!api->on_network_received(&OnNetwork, nullptr)) Log("network hook unavailable - credit boundary not tracked");
    if ((dan || battle) && DeriveSessions(dan, battle)) {
        for (int i = 0; i < g_dan_lay.mode_count; ++i) {
            Gate& g = g_dan_lay.gates[i];
            if (*g.branch != kJb || !PatchCode(g.branch, kJmp)) {
                Log("%s: could not lift the first-track-only check", g.name);
                g_dan_lay.modes[i].state = -1;  // never starts a session
                continue;
            }
            g.patched = true;
            g_dan_on = true;
            Log("%s: available at any point of the credit, back to song select after it (mode %d, Play state %d)",
                g.name, g_dan_lay.modes[i].mode, g_dan_lay.modes[i].state);
        }
    }
    Log("ready");
    return true;
}

void Restore() {
    for (Gate& g : g_dan_lay.gates) {
        if (g.patched) PatchCode(g.branch, kJb);
        g.patched = false;
    }
}

void RequestExit() { InterlockedExchange(&g_exit_requested, 1); }

void SetTickListener(TickListener listener) { g_listener = listener; }

} // namespace fm::credit
