#pragma once

// Game code shapes read by fastboot, as pure byte checks (unit-testable).
// Nothing version-specific is stored.

#include <cstddef>
#include <cstdint>

namespace fb::sites {

inline int Nibble(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// Byte pattern with "??" wildcards, same syntax as ModAPI::scan_pattern.
inline bool Match(const std::uint8_t* code, std::size_t n, const char* pattern) {
    std::size_t i = 0;
    for (const char* p = pattern; *p;) {
        if (*p == ' ') {
            ++p;
            continue;
        }
        if (i >= n) return false;
        if (p[0] == '?' && p[1] == '?') {
            p += 2;
        } else {
            const int hi = Nibble(p[0]), lo = Nibble(p[1]);
            if (hi < 0 || lo < 0 || code[i] != static_cast<std::uint8_t>(hi * 16 + lo)) return false;
            p += 2;
        }
        ++i;
    }
    return true;
}

// earth::StateMachine<T>::tick (a vtable slot of every state machine):
//   if (next >= 0) { terminate(); state = next; step = 0; next = -1; initFunc(); ... }
constexpr const char* kTickPattern =
    "56 8B F1 83 7E ?? 00 7C ?? 8B 06 57 FF 50 ?? 8B 46 ?? 8B CE 89 46 ?? 8B 06 C7 46 ?? 00 00 00 00 "
    "C7 46 ?? FF FF FF FF FF 50 ??";
constexpr std::size_t kTickLength = 42;

struct Machine {
    std::uint32_t state_off = 0;
    std::uint32_t next_off = 0;
    unsigned terminate_slot = 0;
    unsigned init_slot = 0;
};

inline bool ParseTick(const std::uint8_t* c, std::size_t n, Machine& out) {
    if (n < kTickLength || !Match(c, n, kTickPattern)) return false;
    const std::uint8_t next = c[5];
    if (c[17] != next || c[34] != next) return false;
    if (c[14] % 4 != 0 || c[41] % 4 != 0 || c[14] >= 0x80 || c[41] >= 0x80) return false;
    if (c[22] == next || c[22] >= 0x80 || next >= 0x80) return false;
    out.state_off = c[22];
    out.next_off = next;
    out.terminate_slot = c[14] / 4u;
    out.init_slot = c[41] / 4u;
    return true;
}

// A wait of the boot sequence, cut by a same-length byte change. `pattern`
// is unique in the game's code; `offset`/`length` locate the bytes replaced
// inside it; they must equal `original` before anything is written.
struct Cut {
    const char* name;
    const char* group;    // config key that enables it
    const char* pattern;
    std::size_t offset;
    std::size_t length;
    std::uint8_t original[4];
    std::uint8_t patched[4];
};

// Timed states compare the elapsed ms to a constant (`cmp eax, imm32` then
// `jb`/`jbe` = keep waiting): the constant becomes 0. The start delay is
// computed, so its `mov esi, eax` (delay) becomes `xor esi, esi`.
constexpr Cut kCuts[] = {
    // PowerOnTest state 2: (setting % 30 + 2 + ip % 5) seconds before the network test
    {"start delay", "skip_start_delay",
     "83 C4 08 8D 7B ?? 8B CF 8B F0 E8 ?? ?? ?? ?? 0F B6 4D ?? 3B C6 BA 01 00 00 00 0F 43 CA", 8, 2,
     {0x8B, 0xF0}, {0x33, 0xF6}},
    // PowerOnTest states 1, 4, 6: 1000 / 2000 / 1000 ms on screen
    {"test screen wait 1", "skip_test_waits",
     "8D 4E ?? E8 ?? ?? ?? ?? 3D E8 03 00 00 72 ?? 8B 4E ?? 8B 01 FF 50 ?? 8B 4E ?? 8B 46 ?? 41 48 3B C8", 9, 4,
     {0xE8, 0x03, 0x00, 0x00}, {0, 0, 0, 0}},
    {"test screen wait 2", "skip_test_waits",
     "56 8B F1 8D 4E ?? E8 ?? ?? ?? ?? 3D D0 07 00 00 72 ?? 8B 4E ?? 8B 01 FF 50 ??", 12, 4,
     {0xD0, 0x07, 0x00, 0x00}, {0, 0, 0, 0}},
    {"test screen wait 3", "skip_test_waits",
     "E8 ?? ?? ?? ?? 3D E8 03 00 00 72 ?? 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 75 ?? C7 46 ?? 00 00 00 00", 6, 4,
     {0xE8, 0x03, 0x00, 0x00}, {0, 0, 0, 0}},
    // InitializeMecha states 0, 6, 7: 5000 ms countdown, 1000 ms before the
    // board check (its own 10 s timeout is kept), 2000 ms on the result
    {"mecha wait 1", "skip_mecha_waits",
     "8D 4F ?? E8 ?? ?? ?? ?? 3D 88 13 00 00 76 ?? A1 ?? ?? ?? ?? 8D 4C 24 ?? 6A 00", 9, 4,
     {0x88, 0x13, 0x00, 0x00}, {0, 0, 0, 0}},
    {"mecha wait 2", "skip_mecha_waits",
     "8D 4E ?? E8 ?? ?? ?? ?? 3D E8 03 00 00 72 ?? C7 44 24 ?? 00 00 00 00", 9, 4,
     {0xE8, 0x03, 0x00, 0x00}, {0, 0, 0, 0}},
    {"mecha wait 3", "skip_mecha_waits",
     "56 8B F1 8D 4E ?? E8 ?? ?? ?? ?? 3D D0 07 00 00 76 ?? 80 BE ?? ?? ?? ?? 01 75 ?? C7 46 ?? ?? 00 00 00", 12, 4,
     {0xD0, 0x07, 0x00, 0x00}, {0, 0, 0, 0}},
    // InitializeCollab state 0: delivery server check, 10 s timeout
    {"delivery check timeout", "skip_delivery_check",
     "8D 4E ?? E8 ?? ?? ?? ?? 3D 10 27 00 00 76 ?? C7 46 ?? 01 00 00 00 5F 5E 5B C3", 9, 4,
     {0x10, 0x27, 0x00, 0x00}, {0, 0, 0, 0}},
};

inline std::size_t PatternLength(const char* pattern) {
    std::size_t n = 0;
    for (const char* p = pattern; *p;) {
        if (*p == ' ') {
            ++p;
            continue;
        }
        p += 2;
        ++n;
    }
    return n;
}

// The site still holds the game's own bytes (not patched by something else).
inline bool CheckCut(const Cut& cut, const std::uint8_t* code, std::size_t n) {
    if (cut.length > 4 || cut.offset + cut.length > n || !Match(code, n, cut.pattern)) return false;
    for (std::size_t i = 0; i < cut.length; ++i) {
        if (code[cut.offset + i] != cut.original[i]) return false;
    }
    return true;
}

// RVA -> raw file offset, from the PE headers (`h` = the first `n` bytes of
// the module). apply_patch takes file offsets.
inline bool RvaToFileOffset(const std::uint8_t* h, std::size_t n, std::uint32_t rva, std::uint32_t& out) {
    auto u16 = [&](std::size_t o) { return static_cast<std::uint32_t>(h[o] | (h[o + 1] << 8)); };
    auto u32 = [&](std::size_t o) { return u16(o) | (u16(o + 2) << 16); };
    if (n < 0x40 || h[0] != 'M' || h[1] != 'Z') return false;
    const std::size_t pe = u32(0x3C);
    if (pe + 24 > n || u32(pe) != 0x00004550) return false;
    const std::size_t count = u16(pe + 6);
    const std::size_t first = pe + 24 + u16(pe + 20);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t s = first + i * 40;
        if (s + 40 > n) return false;
        const std::uint32_t va = u32(s + 12), raw_size = u32(s + 16), raw = u32(s + 20);
        if (rva >= va && rva - va < raw_size) {
            out = raw + (rva - va);
            return true;
        }
    }
    return false;
}

}  // namespace fb::sites
