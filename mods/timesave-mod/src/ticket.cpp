#include "ticket.h"

#include "sites.h"

#include <windows.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace ts::ticket {

namespace {

constexpr const char* kModName = "timesave_mod";
constexpr DWORD kNewScreenGapMs = 1000;  // browse update silent this long = a new screen next time
constexpr std::uint32_t kMaxItems = 64;

const ModAPI* g_api = nullptr;
std::uint32_t g_ticket = 0;

sites::DecideSite g_decide;
sites::NoneSite g_none;
std::uint32_t g_stride = 0;
std::uint32_t g_id_off = 0;
std::uintptr_t g_decide_fn = 0;      // decide(impl)
std::uintptr_t g_none_index_fn = 0;  // noneIndex(list) -> int
std::uintptr_t g_item_fn = 0;        // item(list, index, 0) -> item*
std::uintptr_t g_cursor_fn = 0;      // cursor(mainline) -> cursor entry (list index inside)

std::uintptr_t g_acted_impl = 0;
DWORD g_last_browse = 0;

void Log(const char* fmt, ...) {
    char msg[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);
    g_api->log(kModName, msg);
}

bool Read(std::uintptr_t va, void* out, std::size_t n) {
    return g_api->read_memory(reinterpret_cast<const void*>(va), out, static_cast<std::uint32_t>(n));
}

std::uint32_t ReadU32(std::uintptr_t va) {
    std::uint32_t v = 0;
    Read(va, &v, 4);
    return v;
}

bool WriteU32(std::uintptr_t va, std::uint32_t v) {
    return g_api->write_memory(reinterpret_cast<void*>(va), reinterpret_cast<const std::uint8_t*>(&v), 4);
}

std::uintptr_t FollowJumps(std::uintptr_t va) {
    for (int i = 0; i < 8; ++i) {
        std::uint8_t op = 0;
        std::int32_t rel = 0;
        if (!Read(va, &op, 1) || op != 0xE9 || !Read(va + 1, &rel, 4)) return va;
        va = va + 5 + static_cast<std::uintptr_t>(rel);
    }
    return va;
}

std::uintptr_t CallTarget(std::uintptr_t call_va) {
    std::int32_t rel = 0;
    if (!Read(call_va + 1, &rel, 4)) return 0;
    return FollowJumps(call_va + 5 + static_cast<std::uintptr_t>(rel));
}

std::uintptr_t ScanUnique(const char* what, const char* pattern) {
    const std::uintptr_t rva = g_api->scan_pattern(kModName, pattern, 0);
    if (!rva) {
        Log("ticket: %s: signature not found", what);
        return 0;
    }
    if (g_api->scan_pattern(kModName, pattern, rva + 1)) {
        Log("ticket: %s: signature is ambiguous", what);
        return 0;
    }
    return g_api->get_module_base() + rva;
}

// __thiscall through __fastcall: ecx = this, edx unused, the rest on the stack.
bool CallDecide(std::uintptr_t impl) {
    __try {
        reinterpret_cast<void(__fastcall*)(std::uintptr_t, void*)>(g_decide_fn)(impl, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CallCursor(std::uintptr_t mainline, std::uintptr_t& out) {
    __try {
        out = reinterpret_cast<std::uintptr_t(__fastcall*)(std::uintptr_t, void*)>(g_cursor_fn)(mainline, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CallNoneIndex(std::uintptr_t list, int& out) {
    __try {
        out = reinterpret_cast<int(__fastcall*)(std::uintptr_t, void*)>(g_none_index_fn)(list, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CallItem(std::uintptr_t list, int index, std::uintptr_t& out) {
    __try {
        out = reinterpret_cast<std::uintptr_t(__fastcall*)(std::uintptr_t, void*, int, int)>(g_item_fn)(
            list, nullptr, index, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Same as the game's "no ticket" button: its item, kind 0, decided.
void ChooseNone(std::uintptr_t impl, std::uintptr_t list) {
    int index = -1;
    std::uintptr_t item = 0;
    if (!CallNoneIndex(list, index) || index < 0 || !CallItem(list, index, item) || !item) {
        Log("ticket: \"no ticket\" entry not found - screen left to the player");
        return;
    }
    const bool ok = WriteU32(impl + g_none.kind_off, 0) && WriteU32(impl + g_none.item_off, item) &&
                    WriteU32(impl + g_decide.next_off, static_cast<std::uint32_t>(g_decide.decided_state));
    Log("ticket: no ticket %s", ok ? "chosen" : "FAILED");
}

// The game's decide button on list index `index`, confirm dialog skipped:
// the cursor entry the handler reads is pointed at `index` for the call only.
void ChooseIndex(std::uintptr_t impl, std::uintptr_t list, int index) {
    std::uintptr_t cursor = 0;
    const std::uintptr_t mainline = ReadU32(impl + g_decide.mainline_off);
    if (!mainline || !CallCursor(mainline, cursor) || !cursor) {
        Log("ticket: cursor not available - no ticket instead");
        ChooseNone(impl, list);
        return;
    }
    const std::uintptr_t index_at = cursor + g_decide.cursor_index_off;
    const std::uint32_t saved = ReadU32(index_at);
    WriteU32(index_at, static_cast<std::uint32_t>(index));
    WriteU32(impl + g_decide.next_off, 0xFFFFFFFFu);
    const bool called = CallDecide(impl);
    WriteU32(index_at, saved);
    const auto next = static_cast<int>(ReadU32(impl + g_decide.next_off));
    const auto kind = static_cast<int>(ReadU32(impl + g_decide.kind_off));
    const std::uintptr_t item = ReadU32(impl + g_decide.item_off);
    if (!called || !item) {
        Log("ticket: the game refused ticket %u (kind %d) - no ticket instead", g_ticket, kind);
        ChooseNone(impl, list);
        return;
    }
    if (next != g_decide.decided_state) {
        WriteU32(impl + g_decide.next_off, static_cast<std::uint32_t>(g_decide.decided_state));
    }
    Log("ticket: %u chosen (kind %d%s)", g_ticket, kind, next != g_decide.decided_state ? ", confirm dialog skipped" : "");
}

// Browse update of the ticket list, every frame it is on screen. esi = impl.
void OnBrowse(RegisterContext& ctx, void*) {
    const DWORD now = GetTickCount();
    const std::uintptr_t impl = ctx.esi;
    const bool same_screen = impl == g_acted_impl && now - g_last_browse < kNewScreenGapMs;
    g_last_browse = now;
    if (same_screen) return;
    g_acted_impl = impl;

    const std::uintptr_t list = ReadU32(impl + g_decide.list_off);
    const std::uintptr_t begin = list ? ReadU32(list) : 0;
    const std::uintptr_t end = list ? ReadU32(list + 4) : 0;
    const std::uint32_t count = begin && end >= begin ? static_cast<std::uint32_t>((end - begin) / g_stride) : 0;
    std::uint32_t ids[kMaxItems] = {};
    std::string offered;
    for (std::uint32_t i = 0; i < count && i < kMaxItems; ++i) {
        ids[i] = ReadU32(begin + i * g_stride + g_id_off);
        offered += (i ? ", " : "") + std::to_string(ids[i]);
    }
    Log("ticket: offered on this play: %s", offered.empty() ? "(none)" : offered.c_str());

    if (g_ticket == 0) {
        ChooseNone(impl, list);
        return;
    }
    const int index = sites::FindTicket(ids, count < kMaxItems ? count : kMaxItems, g_ticket);
    if (index < 0) {
        Log("ticket: %u not offered on this play - no ticket", g_ticket);
        ChooseNone(impl, list);
        return;
    }
    ChooseIndex(impl, list, index);
}

bool Derive() {
    const std::uintptr_t decide = ScanUnique("decide button", sites::kDecidePattern);
    const std::uintptr_t none = ScanUnique("no-ticket button", sites::kNonePattern);
    const std::uintptr_t tid = ScanUnique("ticket id", sites::kTicketIdPattern);
    if (!decide || !none || !tid) return false;

    std::uint8_t dc[sites::kDecideLength] = {}, nc[sites::kNoneLength] = {}, tc[12] = {}, wc[40] = {};
    if (!Read(decide, dc, sizeof(dc)) || !sites::ParseDecideSite(dc, sizeof(dc), g_decide) ||
        !Read(none, nc, sizeof(nc)) || !sites::ParseNoneSite(nc, sizeof(nc), g_none) || !Read(tid, tc, sizeof(tc)) ||
        !sites::ParseTicketIdSite(tc, sizeof(tc), g_id_off)) {
        Log("ticket: code has an unexpected shape");
        return false;
    }
    if (g_none.list_off != g_decide.list_off || g_none.kind_off != g_decide.kind_off ||
        g_none.item_off != g_decide.item_off) {
        Log("ticket: decide and no-ticket buttons disagree on the layout");
        return false;
    }
    g_decide_fn = decide;
    g_cursor_fn = CallTarget(decide + g_decide.cursor_call);
    g_item_fn = CallTarget(decide + g_decide.item_call);
    g_none_index_fn = CallTarget(none + g_none.none_index_call);
    if (!g_item_fn || g_item_fn != CallTarget(none + g_none.item_call) || !g_none_index_fn ||
        !Read(g_none_index_fn, wc, sizeof(wc)) || !sites::ParseListWalk(wc, sizeof(wc), g_stride)) {
        Log("ticket: list functions have an unexpected shape");
        return false;
    }

    char pattern[160];
    sites::BrowsePattern(g_decide, pattern, sizeof(pattern));
    const std::uintptr_t browse = ScanUnique("browse update", pattern);
    if (!browse || CallTarget(browse + sites::BrowseCursorCall()) != CallTarget(decide + g_decide.cursor_call) ||
        CallTarget(browse + sites::BrowseItemCall()) != g_item_fn) {
        if (browse) Log("ticket: browse update does not call the decide button's functions");
        return false;
    }
    const std::uintptr_t base = g_api->get_module_base();
    if (!g_cursor_fn || !g_api->install_mid_hook(kModName, browse - base, &OnBrowse, nullptr)) {
        Log("ticket: hooks failed");
        return false;
    }
    return true;
}

}  // namespace

bool Install(const ModAPI* api, int ticket) {
    g_api = api;
    g_ticket = static_cast<std::uint32_t>(ticket);
    if (!Derive()) {
        Log("ticket: screen left as is on this build - see above");
        return false;
    }
    Log("ticket: auto-select %u%s (list stride 0x%X, id +0x%X, decided state %d)", g_ticket,
        g_ticket == 0 ? " = no ticket" : "", g_stride, g_id_off, g_decide.decided_state);
    return true;
}

}  // namespace ts::ticket
