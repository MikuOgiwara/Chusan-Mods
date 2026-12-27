#pragma once

// Everything the mod needs to know about the game's memory layout is read from
// the game's own code, never kept as a version-specific number. These parsers
// are pure (bytes in, layout out) so they are unit-tested against the real
// bytes of every supported build (tests/real_bytes.h).

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fm::derive {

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
    if (c[17] != next || c[34] != next) return false;  // one and the same field
    if (c[14] % 4 != 0 || c[41] % 4 != 0 || c[14] >= 0x80 || c[41] >= 0x80) return false;
    if (c[22] == next || c[22] >= 0x80 || next >= 0x80) return false;
    out.state_off = c[22];
    out.next_off = next;
    out.terminate_slot = c[14] / 4u;
    out.init_slot = c[41] / 4u;
    return true;
}

// `mov eax,[ecx+impl]; mov al,[eax+flag]; ret`: a GameObject reading a byte
// of its Impl.
struct FlagGetter {
    std::uint32_t impl_off = 0;
    std::uint32_t flag_off = 0;
};

inline std::uint32_t Imm32(const std::uint8_t* c) {
    return static_cast<std::uint32_t>(c[0]) | static_cast<std::uint32_t>(c[1]) << 8 |
           static_cast<std::uint32_t>(c[2]) << 16 | static_cast<std::uint32_t>(c[3]) << 24;
}

inline bool ParseFlagGetter(const std::uint8_t* c, std::size_t n, FlagGetter& out) {
    if (n < 10 || c[0] != 0x8B || c[1] != 0x41 || c[3] != 0x8A || c[4] != 0x80 || c[9] != 0xC3) return false;
    out.impl_off = c[2];
    out.flag_off = Imm32(c + 5);
    return out.flag_off < 0x10000;
}

// `mov eax,[ecx+impl]; add eax, answer; ret`: pointer to a field of the Impl.
struct AnswerGetter {
    std::uint32_t impl_off = 0;
    std::uint32_t answer_off = 0;
};

inline bool ParseAnswerGetter(const std::uint8_t* c, std::size_t n, AnswerGetter& out) {
    if (n < 9 || c[0] != 0x8B || c[1] != 0x41 || c[3] != 0x05 || c[8] != 0xC3) return false;
    out.impl_off = c[2];
    out.answer_off = Imm32(c + 4);
    return out.answer_off < 0x10000;
}

// PlaySelect, song list: once the list says a song is decided
// (`getter(list) == 1`) the game closes the list and moves on. The call to
// the getter is what we hook (register ecx = the list object).
//   mov ecx,[this+list]; call getter; cmp al,1; jne ...; mov ecx,[g]; call ..;
//   mov al,[eax+6]; cmp al,1; jne ...
constexpr const char* kListSitePattern =
    "8B ?? ?? E8 ?? ?? ?? ?? 3C 01 0F 85 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8A 40 06 3C 01 75";
constexpr std::size_t kListSiteCall = 3;  // offset of the `call getter`

// PlaySelect, confirm menu: each frame the game asks the sub-menu whether it
// has an answer (`hasAnswer(sub) == 1`), reads it (`*answerPtr(sub)`) and acts
// on it; `cmp esi, <answer>` is the "start" answer.
constexpr const char* kSubSitePattern =
    "8B ?? ?? E8 ?? ?? ?? ?? 3C 01 74 ?? 8B ?? ?? E8 ?? ?? ?? ?? 3C 01 0F 85 ?? ?? ?? ?? "
    "8B ?? ?? E8 ?? ?? ?? ?? 8B ?? ?? 8B ?? 89 ?? 24 ?? E8 ?? ?? ?? ?? 3C 01 0F 85 ?? ?? ?? ?? 83 ?? ??";
constexpr std::size_t kSubSiteHasAnswerCall = 3;  // the call we hook
constexpr std::size_t kSubSiteAnswerPtrCall = 31;
constexpr std::size_t kSubSiteHasAnswerAgain = 45;  // must be the same function
constexpr std::size_t kSubSiteLength = 61;

inline bool ParseSubSite(const std::uint8_t* c, std::size_t n, int& answer) {
    if (n < kSubSiteLength || !Match(c, n, kSubSitePattern)) return false;
    if ((c[59] & 0xF8) != 0xF8 || c[60] == 0 || c[60] >= 0x80) return false;  // cmp reg, imm8
    answer = c[60];
    return true;
}

// PlayMusic (the state after song select, which the exit skips) is what
// cleans the song-select object up: 500 ms into its state 4 it stops the
// preview for good, and in state 6 it resets the object through a virtual.
//   cmp eax,500; jb ..; mov ecx,[esi+obj]; push edi; call stopPreview; mov edi,[g]; mov ecx,edi; call
constexpr const char* kStopSitePattern = "3D F4 01 00 00 72 ?? 8B ?? ?? 57 E8 ?? ?? ?? ?? 8B 3D ?? ?? ?? ?? 8B CF E8";
constexpr std::size_t kStopSiteCall = 11;
constexpr std::size_t kStopSiteLength = 25;

inline bool ParseStopSite(const std::uint8_t* c, std::size_t n, std::uint32_t& obj_off) {
    if (n < kStopSiteLength || !Match(c, n, kStopSitePattern)) return false;
    if ((c[8] & 0xF8) != 0x48 || (c[8] & 7) == 4) return false;  // mov ecx, [reg+disp8]
    obj_off = c[9];
    return true;
}

// stopPreview(object): `push esi; mov esi,[ecx+8]; push edi; lea ecx,[esi+preview]; call ...`
inline bool IsStopBody(const std::uint8_t* c, std::size_t n) {
    return n >= 11 && c[0] == 0x56 && c[1] == 0x8B && c[2] == 0x71 && c[4] == 0x57 && c[5] == 0x8D &&
           c[6] == 0x8E && c[9] == 0x00 && c[10] == 0x00;
}

//   mov ecx,[ecx+obj]; mov eax,[ecx]; call [eax+slot*4]; push [g]; mov ecx,[g]; call ..; mov ecx,eax; jmp
constexpr const char* kResetSitePattern =
    "8B 49 ?? 8B 01 FF 50 ?? FF 35 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B C8 E9";
constexpr std::size_t kResetSiteLength = 28;

inline bool ParseResetSite(const std::uint8_t* c, std::size_t n, std::uint32_t& obj_off, unsigned& slot) {
    if (n < kResetSiteLength || !Match(c, n, kResetSitePattern)) return false;
    if (c[7] % 4 != 0 || c[7] >= 0x80) return false;
    obj_off = c[2];
    slot = c[7] / 4u;
    return true;
}

// `mov ecx, [reg+disp8]` -> reg index (eax=0 .. edi=7) and disp.
inline bool ParseLoadEcx(const std::uint8_t* c, std::size_t n, int& reg, std::uint32_t& disp) {
    if (n < 3 || c[0] != 0x8B || (c[1] & 0xF8) != 0x48 || (c[1] & 7) == 4) return false;
    reg = c[1] & 7;
    disp = c[2];
    return true;
}

// Dan (course) entry check, `canEnterCourse(credit, &reason)`:
//   cmp dword [esi+played],1; jb next; mov eax,[esp+8]; pop esi; mov dword [eax],5; ret 4
// i.e. "a track was already played in this credit -> reason 5". The `jb` at
// +4 becomes `jmp` to lift it.
constexpr const char* kGatePattern = "83 7E ?? 01 72 ?? 8B 44 24 08 5E C7 00 05 00 00 00 C2 04 00";
constexpr std::size_t kGateLength = 20;

struct Gate {
    std::uint32_t played_off = 0;  // credit data: tracks played so far
    std::size_t branch = 0;        // offset of the `jb`
};

inline bool ParseGate(const std::uint8_t* c, std::size_t n, Gate& out) {
    if (n < kGateLength || !Match(c, n, kGatePattern) || c[2] >= 0x80) return false;
    out.played_off = c[2];
    out.branch = 4;
    return true;
}

// Online battle entry check, same idea: `played >= 1 -> reason 5`.
//   cmp dword [esi+played],1; jb next; mov eax,[esp+0x10]; pop edi; pop esi; mov dword [eax],5; pop ecx; ret 4
constexpr const char* kBattleGatePattern = "83 7E ?? 01 72 ?? 8B 44 24 10 5F 5E C7 00 05 00 00 00 59 C2 04 00";
constexpr std::size_t kBattleGateLength = 22;

inline bool ParseBattleGate(const std::uint8_t* c, std::size_t n, Gate& out) {
    if (n < kBattleGateLength || !Match(c, n, kBattleGatePattern) || c[2] >= 0x80) return false;
    out.played_off = c[2];
    out.branch = 4;
    return true;
}

// Play state 1 update: picks the next state from the credit's play mode.
//   mov edi,[global]; mov ecx,edi; call isNormal; cmp al,1; jne; pop edi; mov [esi+next],<normal>; pop esi; ret
//   mov ecx,edi; call isCourse; ...  mov [esi+next],<course select> ...
//   mov ecx,edi; call ...;       ...  mov [esi+next],<...> ...
//   mov ecx,edi; call isBattle;  cmp al,1; jne; mov [esi+next],<online battle>
constexpr const char* kModeSitePattern =
    "8B 3D ?? ?? ?? ?? 8B CF E8 ?? ?? ?? ?? 3C 01 75 0A 5F C7 46 ?? ?? 00 00 00 5E C3 "
    "8B CF E8 ?? ?? ?? ?? 3C 01 75 0A 5F C7 46 ?? ?? 00 00 00 5E C3 "
    "8B CF E8 ?? ?? ?? ?? 3C 01 75 0A 5F C7 46 ?? ?? 00 00 00 5E C3 "
    "8B CF E8 ?? ?? ?? ?? 3C 01 75 07 C7 46 ?? ?? 00 00 00";
constexpr std::size_t kModeSiteLength = 87;
constexpr std::size_t kModeSiteNormalCall = 8;
constexpr std::size_t kModeSiteCourseCall = 29;
constexpr std::size_t kModeSiteBattleCall = 71;

struct ModeSite {
    std::uint32_t global = 0;       // address of the pointer to the game-state object
    int normal_state = 0;           // Play state entered for a normal play
    int course_state = 0;           // Play state entered for a dan (course select)
    int battle_state = 0;           // Play state entered for an online battle
};

inline bool ParseModeSite(const std::uint8_t* c, std::size_t n, std::uint32_t next_off, ModeSite& out) {
    if (n < kModeSiteLength || !Match(c, n, kModeSitePattern)) return false;
    if (c[20] != next_off || c[41] != next_off || c[62] != next_off || c[82] != next_off) return false;
    out.global = Imm32(c + 2);
    out.normal_state = c[21];
    out.course_state = c[42];
    out.battle_state = c[83];
    return out.global != 0 && out.normal_state != out.course_state && out.battle_state != out.course_state &&
           out.battle_state != out.normal_state;
}

// `mov eax,[ecx+data]; cmp dword [eax+mode],<value>; sete al; ret`
struct ModePred {
    std::uint32_t data_off = 0;
    std::uint32_t mode_off = 0;
    int value = 0;
};

inline bool ParseModePred(const std::uint8_t* c, std::size_t n, ModePred& out) {
    if (n < 11 || c[0] != 0x8B || c[1] != 0x41 || c[3] != 0x83 || c[4] != 0x78 || c[7] != 0x0F || c[8] != 0x94 ||
        c[9] != 0xC0 || c[10] != 0xC3) {
        return false;
    }
    out.data_off = c[2];
    out.mode_off = c[5];
    out.value = c[6];
    return true;
}

// Among `count` pointer-sized fields of an owner, the one field pointing to an
// object whose vtable is `vtable`. Ambiguous or absent = false.
template <typename ReadVtable>
bool FindUniqueField(const std::uint32_t* fields, std::size_t count, std::uint32_t vtable, ReadVtable read_vtable,
                     std::uint32_t& offset) {
    int found = 0;
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t vt = 0;
        if (!fields[i] || !read_vtable(fields[i], vt) || vt != vtable) continue;
        offset = static_cast<std::uint32_t>(i * 4);
        ++found;
    }
    return found == 1;
}

// Number cast digit layout: after a glyph the pen moves on by the cast data's
// digit gap (a short), unless the next char is '.' or ','.
//   cmp al,','; je ..; mov r,[this+data]; movss ..; movsx r,word [r+gap]; ...
constexpr const char* kGapPattern =
    "3C 2C 74 ?? 8B ?? ?? F3 0F 10 ?? ?? 0F BF ?? ?? 66 0F 6E C0 0F 5B C0 F3 0F 58 C8";
constexpr std::size_t kGapLength = 27;

struct GapRead {
    std::uint32_t data_off = 0;  // number cast -> its data
    std::uint32_t gap_off = 0;   // data -> digit gap (short)
};

inline bool ParseGapRead(const std::uint8_t* c, std::size_t n, GapRead& out) {
    if (n < kGapLength || !Match(c, n, kGapPattern)) return false;
    // disp8 loads, and the movsx reads through the register the first load filled
    if ((c[5] & 0xC0) != 0x40 || (c[14] & 0xC0) != 0x40 || ((c[5] >> 3) & 7) != (c[14] & 7)) return false;
    if (c[6] >= 0x80 || c[15] >= 0x80) return false;
    out.data_off = c[6];
    out.gap_off = c[15];
    return true;
}

// The game's "set number of cast <id> of layer <id>" call as the music info
// object makes it for the track number: `this` in ecx, then
// (layer, cast, whole, fraction double, flag) on the stack.
constexpr const char* kTrackSitePattern =
    "6A 00 83 EC 08 0F 57 C0 40 8B CE F2 0F 11 04 24 50 68 15 00 08 01 68 00 00 08 01 E8 ?? ?? ?? ??";
constexpr std::size_t kTrackSiteLength = 32;
constexpr std::size_t kTrackSiteCall = 27;

struct TrackSite {
    std::uint32_t cast_id = 0;
};

inline bool ParseTrackSite(const std::uint8_t* c, std::size_t n, TrackSite& out) {
    if (n < kTrackSiteLength || !Match(c, n, kTrackSitePattern)) return false;
    std::uint32_t cast = 0, layer = 0;
    std::memcpy(&cast, c + 18, 4);
    std::memcpy(&layer, c + 23, 4);
    if ((cast & 0xFFFF0000u) != layer) return false;  // the cast belongs to the layer pushed next to it
    out.cast_id = cast;
    return true;
}

}  // namespace fm::derive
