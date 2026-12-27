#include "freedom.h"

#include "env.h"
#include "logic.h"

#include <windows.h>

#include <cstdint>
#include <cstring>

namespace fm::freedom {

namespace {

// Signatures unique on 2.47 and 2.50.
struct Patch {
    const char* name;
    const char* pattern;
    int site;              // byte offset of the patched bytes inside the match
    int len;
    std::uint8_t expected[4];
    std::uint8_t wanted[4];
    std::uint8_t* where;
    bool applied;
};

// imm32 of `mov eax, 3; ret` - the credit's track count
Patch g_count = {"max_tracks_count",
    "CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC B8 03 00 00 00 C3 CC CC CC CC CC CC CC CC CC CC 8B",
    24, 4, {0x03, 0, 0, 0}, {0, 0, 0, 0}, nullptr, false};
// modrm of `cmova esi, eax` -> `cmova eax, eax`: lifts the hard cap (9)
Patch g_cap = {"max_tracks_cap",
    "75 0B 5F 5E 5D 8D 41 01 5B 83 C4 08 C3 B8 09 00 00 00 3B F0 5F 0F 47 F0 8B C6 5E 5D 5B 83 C4 08 C3 CC CC CC CC CC CC",
    23, 1, {0xF0}, {0xC0}, nullptr, false};

// 2.55 has the cap twice in the same function: on an early return and at its end
Patch g_cap_early = {"max_tracks_cap (early return)",
    "8B F0 B8 09 00 00 00 3B F0 5F 0F 47 F0 8B C6 5E 5B C3 80 BF ?? ?? ?? ?? 00 74 ?? 5F 5E B8 01 00 00 00 5B C3",
    12, 1, {0xF0}, {0xC0}, nullptr, false};
Patch g_cap_end = {"max_tracks_cap (end)",
    "84 C0 74 01 46 B8 09 00 00 00 3B F0 5F 0F 47 F0 8B C6 5E 5B C3 CC",
    15, 1, {0xF0}, {0xC0}, nullptr, false};

bool Resolve(Patch& p) {
    std::uintptr_t rva = api->scan_pattern(kModName, p.pattern, 0);
    if (!rva) {
        Log("%s: signature not found", p.name);
        return false;
    }
    if (api->scan_pattern(kModName, p.pattern, rva + 1)) {
        Log("%s: signature is ambiguous", p.name);
        return false;
    }
    auto* where = reinterpret_cast<std::uint8_t*>(api->get_module_base() + rva + p.site);
    std::uint8_t current[4] = {};
    if (!api->read_memory(where, current, p.len) || std::memcmp(current, p.expected, p.len) != 0) {
        Log("%s: bytes at the site are not the expected ones (already patched?)", p.name);
        return false;
    }
    p.where = where;
    return true;
}

bool WriteBytes(std::uint8_t* where, const std::uint8_t* data, int len) {
    DWORD old = 0;
    if (!VirtualProtect(where, len, PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(where, data, len);
    VirtualProtect(where, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), where, len);
    return true;
}

bool Write(Patch& p) {
    if (!WriteBytes(p.where, p.wanted, p.len)) {
        Log("%s: could not write", p.name);
        return false;
    }
    p.applied = true;
    return true;
}

void Undo(Patch& p) {
    if (!p.applied) return;
    WriteBytes(p.where, p.expected, p.len);
    p.applied = false;
}

} // namespace

void Restore() {
    Undo(g_cap);
    Undo(g_cap_early);
    Undo(g_cap_end);
    Undo(g_count);
}

bool Apply(int tracks) {
    if (!Resolve(g_count)) return false;
    const bool two_caps = api->scan_pattern(kModName, g_cap_early.pattern, 0) != 0;
    if (two_caps ? !Resolve(g_cap_early) || !Resolve(g_cap_end) : !Resolve(g_cap)) return false;
    g_count.wanted[0] = static_cast<std::uint8_t>(tracks);
    if (!Write(g_count)) return false;
    if (two_caps ? !Write(g_cap_early) || !Write(g_cap_end) : !Write(g_cap)) {
        Restore();
        return false;
    }
    Log("freedom on: %d tracks per credit, hard cap lifted", tracks);
    return true;
}


} // namespace fm::freedom
