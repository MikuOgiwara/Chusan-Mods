#pragma once

// Game code shapes read by autoretry, as pure byte checks so they are
// unit-tested against the real bytes of every supported build
// (tests/real_bytes.h). Nothing version-specific is stored.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ar::sites {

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

inline std::uint32_t U32(const std::uint8_t* c) {
    std::uint32_t v;
    std::memcpy(&v, c, 4);
    return v;
}

// trackEnded(playData):
//   lea ecx,[esi+judged]; call allNotesJudged; cmp al,1; je yes
//   mov al,[esi+m0]; or al,[esi+m1]; or al,[esi+m2]; cmp al,1; jne normal
//   lea ecx,[esi+life]; call lifeIsOut; jmp
//   normal: lea ecx,[esi+skip]; call skipFlag
constexpr const char* kEndedPattern =
    "53 56 8B F1 32 DB 8D 4E ?? E8 ?? ?? ?? ?? 3C 01 74 ?? 8A 86 ?? ?? ?? ?? 0A 86 ?? ?? ?? ?? 0A 86 ?? ?? ?? ?? "
    "3C 01 75 ?? 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? EB ?? 8D 8E ?? ?? ?? ?? E8";
constexpr std::size_t kEndedLength = 60;
constexpr std::size_t kEndedJudgedCall = 9;
constexpr std::size_t kEndedFlagCall = 59;

// Same test on 2.55, the modes tested one by one:
//   cmp [esi+m0],bl; jne life; cmp [esi+m1],bl; jne life; cmp [esi+m2],bl; jne life
//   lea ecx,[esi+skip]; call skipFlag; jmp; life: lea ecx,[esi+life]; call lifeIsOut
constexpr const char* kEndedSplitPattern =
    "53 56 8B F1 32 DB 8D 4E ?? E8 ?? ?? ?? ?? 3C 01 74 ?? 38 9E ?? ?? ?? ?? 75 ?? 38 9E ?? ?? ?? ?? 75 ?? "
    "38 9E ?? ?? ?? ?? 75 ?? 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? EB ?? 8D 8E ?? ?? ?? ?? E8";
constexpr std::size_t kEndedReadLength = 62;  // enough for both shapes

struct EndedSite {
    std::uint32_t judged_off = 0;   // note counters, argument of allNotesJudged
    std::uint32_t mode_off[3] = {}; // "this track ends on its life" modes (course, ...)
    std::uint32_t skip_off = 0;     // object holding the "ended by a skill / track skip" flag
    std::size_t flag_call = kEndedFlagCall;
};

inline bool ParseEndedSite(const std::uint8_t* c, std::size_t n, EndedSite& out) {
    if (n >= kEndedReadLength && Match(c, n, kEndedSplitPattern) && c[8] < 0x80) {
        out.judged_off = c[8];
        out.mode_off[0] = U32(c + 20);
        out.mode_off[1] = U32(c + 28);
        out.mode_off[2] = U32(c + 36);
        out.skip_off = U32(c + 44);
        out.flag_call = 48;
        return out.skip_off < 0x10000 && out.mode_off[0] < 0x10000 && out.mode_off[1] < 0x10000 && out.mode_off[2] < 0x10000;
    }
    if (n < kEndedLength || !Match(c, n, kEndedPattern) || c[8] >= 0x80) return false;
    out.judged_off = c[8];
    out.mode_off[0] = U32(c + 20);
    out.mode_off[1] = U32(c + 26);
    out.mode_off[2] = U32(c + 32);
    out.skip_off = U32(c + 55);
    return out.skip_off < 0x10000 && out.mode_off[0] < 0x10000 && out.mode_off[1] < 0x10000 && out.mode_off[2] < 0x10000;
}

// skipFlag(object): mov al,[ecx+flag]; ret
constexpr const char* kFlagPattern = "8A 81 ?? ?? ?? ?? C3";
constexpr std::size_t kFlagLength = 7;

inline bool ParseFlagGetter(const std::uint8_t* c, std::size_t n, std::uint32_t& flag_off) {
    if (n < kFlagLength || !Match(c, n, kFlagPattern)) return false;
    flag_off = U32(c + 2);
    return flag_off < 0x10000;
}

// earth::StateMachine, "apply the requested transition" (one of the vtable
// slots of projGame::PlayMusic):
//   cmp dword [esi+next],0; jl return
//   call [vt+term]; mov eax,[esi+next]; mov ecx,esi; mov [esi+state],eax
//   mov dword [esi+..],0; mov dword [esi+next],-1; call [vt+init]
constexpr const char* kTickPattern =
    "56 8B F1 83 7E ?? 00 7C ?? 8B 06 57 FF 50 ?? 8B 46 ?? 8B CE 89 46 ?? 8B 06 C7 46 ?? 00 00 00 00 "
    "C7 46 ?? FF FF FF FF FF 50 ??";
constexpr std::size_t kTickLength = 42;

struct TickSite {
    std::uint32_t state_off = 0;
    std::uint32_t next_off = 0;   // requested state, -1 = none
    std::uint32_t init_slot = 0;  // vtable slot of the "enter the state" dispatcher
};

inline bool ParseTickSite(const std::uint8_t* c, std::size_t n, TickSite& out) {
    if (n < kTickLength || !Match(c, n, kTickPattern)) return false;
    if (c[5] != c[17] || c[5] != c[34] || c[5] >= 0x80 || c[22] >= 0x80 || c[41] >= 0x80 || c[41] % 4) return false;
    out.next_off = c[5];
    out.state_off = c[22];
    out.init_slot = c[41] / 4;
    return out.state_off != out.next_off;
}

// The "enter the state" dispatcher: push ebx; mov ebx,ecx; push ebp; push esi
// = 5 bytes without a relative operand, hooked at its entry (ecx = machine).
constexpr const char* kInitPattern = "53 8B D9 55 56 8B 73 ?? 2B 73 ??";
constexpr std::size_t kInitLength = 11;

// What the mod does when the playing state is about to test the end.
enum class Action { None, Restart };

// `skip_flag`: the track was ended by a skill or the track skip setting.
// A track that ends because every note was judged, a mode that ends on its
// life (course), versus play and a synchronised end are left to the game.
inline Action Decide(bool skip_flag, bool all_judged, bool life_mode, bool versus, bool synced, int done, int limit) {
    if (!skip_flag || all_judged || life_mode || versus || synced) return Action::None;
    if (limit > 0 && done >= limit) return Action::None;
    return Action::Restart;
}

}  // namespace ar::sites
