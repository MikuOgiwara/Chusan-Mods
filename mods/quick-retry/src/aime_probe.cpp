#include "aime_probe.h"

#include <chusan/modapi.h>

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "log.h"
#include "segatools.h"

namespace qr::aime_probe {

namespace {

constexpr const char* kClass = "amdaemon::ctrl::AimeCtrl";
constexpr unsigned kSlots = 8;
constexpr long kArgLogs = 3;  // hits logged with arguments, per slot and per burst

const ModAPI* g_api = nullptr;
std::uintptr_t g_vtable = 0;

struct SlotTag {
    unsigned slot;
    bool hooked;
    volatile long hits;
    volatile long foreign;   // same code reached with another class's this
    volatile long arg_logs;  // remaining hits to log with their arguments
};

SlotTag g_tags[kSlots];

void* volatile g_ctrl_instance = nullptr;

// Call trace on the Aime functions the loader's recipes point at. Records who
// calls what, with which arguments - enough to replay the login's exact
// sequence. Observation only: a mid-hook at the function's first instruction,
// where [esp] is the return address and [esp+4...] the stack arguments.
struct FnTag {
    const char* recipe;
    const char* label;
    int nargs;         // stack arguments to log (this is in ecx)
    bool count_only;   // called every frame: count, don't log each call
    volatile long calls;
    long last_count;
};

FnTag g_fns[] = {
    {"aime_begin_scan", "AimeAccess::beginScan", 3, false, 0, 0},
    {"aime_start_scan", "AimeAccess::rescan", 0, false, 0, 0},
    {"aime_stop_scan", "AimeAccess::stopScan", 0, false, 0, 0},
    {"aime_ctrl_start", "AimeCtrl::start", 2, false, 0, 0},
    {"aime_ctrl_cancel", "AimeCtrl::cancel", 1, false, 0, 0},
    {"aime_ctrl_set_led_status", "AimeCtrl::setLedStatus", 2, false, 0, 0},
    {"aime_ctrl_can_start", "AimeCtrl::canStart", 1, true, 0, 0},
    {"aime_get_confirm", "AimeAccess::getConfirm", 0, true, 0, 0},
    {"aime_is_scanning", "AimeAccess::isScanning", 0, true, 0, 0},
};
constexpr unsigned kFnCount = sizeof(g_fns) / sizeof(g_fns[0]);

bool from_this_mod(std::uintptr_t address) {
    HMODULE caller = nullptr;
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(address), &caller);
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(&from_this_mod), &self);
    return caller != nullptr && caller == self;
}

void OnAimeFn(RegisterContext& ctx, void* user_data) {
    FnTag* fn = static_cast<FnTag*>(user_data);
    const long n = InterlockedIncrement(&fn->calls);
    if (fn->count_only) return;
    if (n > 60 && (n % 100) != 0) return;

    std::uint32_t stack[4] = {};
    g_api->read_memory(reinterpret_cast<const void*>(ctx.esp), stack, sizeof(stack));
    const std::uintptr_t base = g_api->get_module_base();
    const bool ours = from_this_mod(stack[0]);

    char args[64] = "";
    int len = 0;
    for (int i = 0; i < fn->nargs && i < 3; ++i) {
        len += std::snprintf(args + len, sizeof(args) - len, "%s%u", i ? ", " : "",
                             static_cast<unsigned>(stack[1 + i]));
    }
    logf("aime trace: %s(%s) #%ld this=0x%08X from %s+0x%08X",
         fn->label, args, n, ctx.ecx, ours ? "quick_retry" : "game",
         ours ? 0u : static_cast<unsigned>(stack[0] - base));
}

void hook_recipes() {
    const std::size_t needed = offsetof(ModAPI, resolve_recipe) + sizeof(g_api->resolve_recipe);
    if (g_api->struct_version < needed) {
        logf("aime trace: loader has no resolve_recipe - trace off");
        return;
    }
    const std::uintptr_t base = g_api->get_module_base();
    unsigned hooked = 0;
    for (unsigned i = 0; i < kFnCount; ++i) {
        const std::uintptr_t address = g_api->resolve_recipe(g_fns[i].recipe);
        if (address <= base) continue;
        if (g_api->install_mid_hook(kModName, address - base, &OnAimeFn, &g_fns[i])) ++hooked;
    }
    logf("aime trace: %u/%u Aime functions traced", hooked, kFnCount);
}

long g_last_hits[kSlots];
long g_last_rate[kSlots];
ULONGLONG g_last_summary_ms = 0;
bool g_card_was_down = false;
int g_scan_key = 0;
bool g_any_hit_logged = false;

void OnAimeSlot(RegisterContext& ctx, void* user_data) {
    SlotTag* tag = static_cast<SlotTag*>(user_data);

    // The base-class slots could in principle be reached by another class.
    // Only count calls whose this really is an AimeCtrl.
    std::uintptr_t vptr = 0;
    if (!g_api->read_memory(reinterpret_cast<const void*>(ctx.ecx), &vptr, sizeof(vptr)) ||
        vptr != g_vtable) {
        InterlockedIncrement(&tag->foreign);
        return;
    }

    InterlockedIncrement(&tag->hits);
    g_ctrl_instance = reinterpret_cast<void*>(ctx.ecx);

    // Capture the call, not the memory: who called (return address) and with
    // what (first stack arguments). At the first instruction [esp] is the
    // return address and [esp+4] the first stack argument.
    if (InterlockedDecrement(&tag->arg_logs) >= 0) {
        std::uint32_t stack[4] = {};
        g_api->read_memory(reinterpret_cast<const void*>(ctx.esp), stack, sizeof(stack));
        const std::uintptr_t base = g_api->get_module_base();
        const unsigned caller = stack[0] > base ? static_cast<unsigned>(stack[0] - base) : 0u;
        logf("aime: slot %u hit, thread=%lu this=0x%08X edx=0x%08X caller=+0x%08X "
             "args=0x%08X 0x%08X 0x%08X",
             tag->slot, GetCurrentThreadId(), ctx.ecx, ctx.edx, caller,
             stack[1], stack[2], stack[3]);
    }
}

} // namespace

bool init(const ModAPI* api) {
    g_api = api;

    g_vtable = api->resolve_class_vtable(kClass);
    if (g_vtable == 0) {
        logf("aime probe: %s not resolvable on this build", kClass);
        return false;
    }

    const std::uintptr_t base = api->get_module_base();
    unsigned installed = 0;

    // Slot 0 is the destructor.
    for (unsigned slot = 1; slot < kSlots; ++slot) {
        SlotTag* tag = &g_tags[slot];
        tag->slot = slot;
        tag->arg_logs = kArgLogs;

        std::uintptr_t address = 0;
        if (!api->read_memory(reinterpret_cast<const void*>(g_vtable + slot * sizeof(address)),
                              &address, sizeof(address)) ||
            address <= base) {
            continue;
        }

        if (api->install_mid_hook(kModName, address - base, &OnAimeSlot, tag)) {
            tag->hooked = true;
            ++installed;
            logf("aime probe: hooked slot %u at rva 0x%08X", slot,
                 static_cast<unsigned>(address - base));
        }
    }

    hook_recipes();

    const segatools::CardKey key = segatools::find_card_key();
    g_scan_key = key.vk;

    logf("aime probe: %u slot(s) of %s hooked (vtable 0x%08X). Once per second the "
         "log shows each slot's calls per second; present the card mid-song and "
         "watch what changes.",
         installed, kClass, static_cast<unsigned>(g_vtable));
    return installed > 0;
}

void* aime_ctrl_instance() {
    return g_ctrl_instance;
}

void on_frame() {
    if (g_vtable == 0) return;

    // Card key edges, when a key stands for the card: they are the reference
    // points the rates are read against. Each edge re-opens argument logging.
    const int vk = g_scan_key;
    if (vk > 0) {
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (down != g_card_was_down) {
            logf("aime probe: card key %s", down ? "DOWN (card presented)" : "UP (card removed)");
            if (down) {
                for (unsigned s = 1; s < kSlots; ++s) InterlockedExchange(&g_tags[s].arg_logs, kArgLogs);
            }
            g_card_was_down = down;
        }
    }

    const ULONGLONG now = GetTickCount64();
    if (now - g_last_summary_ms < 1000) return;
    g_last_summary_ms = now;

    // One line per second, but only when the pattern changes: a reader the game
    // polls steadily shows up as one line, and a card presented shows up as the
    // line after it.
    long rate[kSlots] = {};
    bool changed = false;

    long fn_rate[kFnCount] = {};
    for (unsigned i = 0; i < kFnCount; ++i) {
        const long calls = g_fns[i].calls;
        fn_rate[i] = calls - g_fns[i].last_count;
        g_fns[i].last_count = calls;
    }
    for (unsigned s = 1; s < kSlots; ++s) {
        const long hits = g_tags[s].hits;
        rate[s] = hits - g_last_hits[s];
        g_last_hits[s] = hits;
        if (rate[s] != g_last_rate[s]) changed = true;
        g_last_rate[s] = rate[s];
    }

    if (!changed && g_any_hit_logged) return;
    g_any_hit_logged = true;

    char line[256];
    int n = std::snprintf(line, sizeof(line), "aime rates/s:");
    for (unsigned s = 1; s < kSlots && n > 0 && n < static_cast<int>(sizeof(line)); ++s) {
        if (!g_tags[s].hooked) continue;
        n += std::snprintf(line + n, sizeof(line) - n, " s%u=%ld", s, rate[s]);
    }
    for (unsigned i = 0; i < kFnCount && n > 0 && n < static_cast<int>(sizeof(line)); ++i) {
        if (!g_fns[i].count_only) continue;
        n += std::snprintf(line + n, sizeof(line) - n, " %s=%ld",
                           g_fns[i].recipe + 5, fn_rate[i]);  // drop the "aime_" prefix
    }
    logf("%s%s", line, g_card_was_down ? "  [card key down]" : "");
}

} // namespace qr::aime_probe
