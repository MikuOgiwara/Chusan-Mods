#include "patches.h"

#include "sites.h"

#include <chusan/code.h>

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ts::patches {

namespace {

constexpr const char* kModName = "timesave_mod";

struct Patch {
    const char* name;
    const char* pattern;
    int original_ms;
    std::uint8_t* where = nullptr;   // the imm32
    std::uintptr_t timer_fn = 0;     // `call timerStart` target, must match between sites
    std::uint8_t original[4] = {};
    bool applied = false;
};

Patch g_page = {"attention page wait", sites::kAttentionPagePattern, sites::kAttentionPageMs};
Patch g_second = {"attention second page wait", sites::kAttentionSecondPagePattern, sites::kAttentionSecondPageMs};

const ModAPI* g_api = nullptr;

void Log(const char* fmt, const char* a = "", int b = 0) {
    char msg[256];
    std::snprintf(msg, sizeof(msg), fmt, a, b);
    g_api->log(kModName, msg);
}

std::uintptr_t FollowJumps(std::uintptr_t va) {
    for (int i = 0; i < 8; ++i) {
        std::uint8_t op = 0;
        std::int32_t rel = 0;
        if (!g_api->read_memory(reinterpret_cast<const void*>(va), &op, 1) || op != 0xE9 ||
            !g_api->read_memory(reinterpret_cast<const void*>(va + 1), &rel, 4)) {
            return va;
        }
        va = va + 5 + static_cast<std::uintptr_t>(rel);
    }
    return va;
}

bool Resolve(Patch& p) {
    const std::uintptr_t rva = g_api->scan_pattern(kModName, p.pattern, 0);
    if (!rva) {
        Log("%s: signature not found", p.name);
        return false;
    }
    if (g_api->scan_pattern(kModName, p.pattern, rva + 1)) {
        Log("%s: signature is ambiguous", p.name);
        return false;
    }
    const std::uintptr_t site = g_api->get_module_base() + rva;
    std::uint8_t code[sites::kTimerSiteLength] = {};
    sites::TimerSite t;
    if (!g_api->read_memory(reinterpret_cast<const void*>(site), code, sizeof(code)) ||
        !sites::ParseTimerSite(code, sizeof(code), p.original_ms, t)) {
        Log("%s: not the expected code or wait (already patched?)", p.name);
        return false;
    }
    std::int32_t rel = 0;
    std::memcpy(&rel, code + t.timer_call + 1, 4);
    p.timer_fn = FollowJumps(site + t.timer_call + 5 + static_cast<std::uintptr_t>(rel));
    p.where = reinterpret_cast<std::uint8_t*>(site + t.imm_offset);
    std::memcpy(p.original, code + t.imm_offset, 4);
    return true;
}

bool WriteBytes(std::uint8_t* where, const std::uint8_t* data, std::size_t len) {
    DWORD old = 0;
    if (!VirtualProtect(where, len, PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(where, data, len);
    VirtualProtect(where, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), where, len);
    return true;
}

bool Write(Patch& p, int ms) {
    std::uint8_t value[4];
    sites::EncodeMs(ms, p.original_ms, value);
    if (!WriteBytes(p.where, value, 4)) {
        Log("%s: could not write", p.name);
        return false;
    }
    p.applied = true;
    return true;
}

void Undo(Patch& p) {
    if (!p.applied) return;
    WriteBytes(p.where, p.original, 4);
    p.applied = false;
}

}  // namespace

static std::uint8_t* g_map_branch = nullptr;
static bool g_map_applied = false;

static std::uint32_t ResultNextField() {
    const std::uintptr_t vt = g_api->resolve_class_vtable("projView::PlayMusicResultAllObject::Impl");
    if (!vt) return 0;
    for (unsigned slot = 0; slot < 12; ++slot) {
        std::uint32_t fn = 0;
        std::uint8_t code[sites::kTickLength] = {};
        sites::Machine m;
        if (!g_api->read_memory(reinterpret_cast<const void*>(vt + slot * 4), &fn, 4) || !fn ||
            !chusan::code::read_original(g_api, chusan::code::follow_jumps(g_api, fn), code, sizeof(code))) {
            continue;
        }
        if (sites::ParseTick(code, sizeof(code), m)) return m.next_off;
    }
    return 0;
}

bool ApplyMapSkip(const ModAPI* api) {
    g_api = api;
    const char* pattern = sites::kMapSkipPattern;
    std::uintptr_t rva = api->scan_pattern(kModName, pattern, 0);
    if (!rva) rva = api->scan_pattern(kModName, pattern = sites::kMapSkipFarPattern, 0);
    if (!rva || api->scan_pattern(kModName, pattern, rva + 1)) {
        Log("map result: %s", rva ? "signature is ambiguous" : "signature not found");
        return false;
    }
    const std::uintptr_t site = api->get_module_base() + rva;
    std::uint8_t code[sites::kMapSkipLength] = {}, target[13] = {};
    sites::MapSkipSite m;
    const std::uint32_t next_off = ResultNextField();
    if (!api->read_memory(reinterpret_cast<const void*>(site), code, sizeof(code)) ||
        !sites::ParseMapSkipSite(code, sizeof(code), m) ||
        !api->read_memory(reinterpret_cast<const void*>(site + m.target_rel), target, sizeof(target)) || !next_off ||
        !sites::IsMapSkipTarget(target, sizeof(target), next_off)) {
        Log("map result: %s", "code has an unexpected shape (already patched?)");
        return false;
    }
    g_map_branch = reinterpret_cast<std::uint8_t*>(site + m.branch);
    const std::uint8_t jmp = 0xEB;
    if (!WriteBytes(g_map_branch, &jmp, 1)) {
        Log("map result: %s", "could not write");
        return false;
    }
    g_map_applied = true;
    Log("map result: %s", "map progress screen skipped (game's own no-map branch)");
    return true;
}

bool ApplyIntroSkip(const ModAPI* api) {
    g_api = api;
    const std::uintptr_t rva = api->scan_pattern(kModName, sites::kIntroWaitPattern, 0);
    if (!rva || api->scan_pattern(kModName, sites::kIntroWaitPattern, rva + 1)) {
        Log("attract intro: %s", rva ? "signature is ambiguous" : "not found on this build (or already patched)");
        return false;
    }
    static std::uint8_t headers[0x1000];
    std::uint8_t code[sites::kIntroWaitLength] = {};
    std::uint32_t file_offset = 0;
    const std::uintptr_t base = api->get_module_base();
    if (!api->read_memory(reinterpret_cast<const void*>(base + rva), code, sizeof(code)) ||
        !sites::ParseIntroWaitSite(code, sizeof(code)) ||
        !api->read_memory(reinterpret_cast<const void*>(base), headers, sizeof(headers)) ||
        !sites::RvaToFileOffset(headers, sizeof(headers), static_cast<std::uint32_t>(rva + sites::kIntroWaitPush),
                                file_offset)) {
        Log("attract intro: %s", "unexpected code - left as is");
        return false;
    }
    return api->apply_patch(kModName, "attract intro page waits", file_offset, code + sites::kIntroWaitPush,
                            sites::kIntroWaitPatched, static_cast<std::uint32_t>(sites::kIntroWaitPushLength));
}

bool ApplyAttention(const ModAPI* api, int ms) {
    g_api = api;
    if (!Resolve(g_page) || !Resolve(g_second)) return false;
    if (g_page.timer_fn != g_second.timer_fn) {
        Log("attention: the two waits do not start the same timer - left as is");
        return false;
    }
    if (!Write(g_page, ms)) return false;
    if (!Write(g_second, ms)) {
        Undo(g_page);
        return false;
    }
    Log("attention screen: waits shortened to %s%d ms (game: 4000 / 3000)", "", ms < 0 ? 0 : ms);
    return true;
}

void RestoreAll() {
    if (g_map_applied) {
        const std::uint8_t je = 0x74;
        WriteBytes(g_map_branch, &je, 1);
        g_map_applied = false;
    }
    Undo(g_second);
    Undo(g_page);
}

}  // namespace ts::patches
