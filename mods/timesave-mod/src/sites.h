#pragma once

// Game code sites patched by timesave, as pure byte checks so they are
// unit-tested against the real bytes of every supported build
// (tests/real_bytes.h). Nothing version-specific is stored: the sites are
// found by signature, and each patch checks the original value first.

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace ts::sites {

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

// Entry attention screen ("do not hit the pad / keep your head away", shown
// after the card): its state machine starts a fixed wait on each page:
//   push esi; mov esi,ecx; mov ecx,[esi+view]; call showPage;
//   push <ms>; lea ecx,[esi+timer]; call timerStart; pop esi; ret
constexpr int kAttentionPageMs = 4000;        // first page
constexpr int kAttentionSecondPageMs = 3000;  // second page (only in some cases)

constexpr const char* kAttentionPagePattern =
    "56 8B F1 8B 4E ?? E8 ?? ?? ?? ?? 68 A0 0F 00 00 8D 4E ?? E8 ?? ?? ?? ?? 5E C3";
constexpr const char* kAttentionSecondPagePattern =
    "56 8B F1 8B 4E ?? E8 ?? ?? ?? ?? 68 B8 0B 00 00 8D 4E ?? E8 ?? ?? ?? ?? 5E C3";
constexpr std::size_t kTimerSiteLength = 26;

struct TimerSite {
    std::size_t imm_offset = 0;  // the wait, imm32 of `push <ms>`
    std::size_t timer_call = 0;  // `call timerStart` (both sites must call the same function)
    int value = 0;
};

inline std::int32_t Imm32(const std::uint8_t* c) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(c[0]) | static_cast<std::uint32_t>(c[1]) << 8 |
                                     static_cast<std::uint32_t>(c[2]) << 16 | static_cast<std::uint32_t>(c[3]) << 24);
}

// The site must still hold the game's own wait: an already patched or
// unknown value is refused.
inline bool ParseTimerSite(const std::uint8_t* c, std::size_t n, int expected_ms, TimerSite& out) {
    if (n < kTimerSiteLength) return false;
    if (c[0] != 0x56 || c[1] != 0x8B || c[2] != 0xF1 || c[3] != 0x8B || c[4] != 0x4E || c[6] != 0xE8 ||
        c[11] != 0x68 || c[16] != 0x8D || c[17] != 0x4E || c[19] != 0xE8 || c[24] != 0x5E || c[25] != 0xC3) {
        return false;
    }
    if (Imm32(c + 12) != expected_ms) return false;
    out.imm_offset = 12;
    out.timer_call = 19;
    out.value = expected_ms;
    return true;
}

// New wait as imm32 bytes, between 0 and the game's own wait.
inline void EncodeMs(int ms, int original_ms, std::uint8_t out[4]) {
    if (ms < 0) ms = 0;
    if (ms > original_ms) ms = original_ms;
    const auto v = static_cast<std::uint32_t>(ms);
    out[0] = static_cast<std::uint8_t>(v);
    out[1] = static_cast<std::uint8_t>(v >> 8);
    out[2] = static_cast<std::uint8_t>(v >> 16);
    out[3] = static_cast<std::uint8_t>(v >> 24);
}

// ---------------------------------------------------------------------------
// Ticket select screen (projView::PlayTicketSelectObject::Impl).
//
// Decide button handler, `decide(impl)`:
//   push esi; mov esi,ecx; push edi; mov ecx,[esi+mainline]; call cursor;   <- eax = cursor entry
//   mov ecx,[esi+list]; push 0; push [eax+index]; call item;               <- hook here, eax swappable
//   mov edi,eax; mov ecx,edi; mov [esi+item],edi; call genre; cmp eax,3; ja; jmp [table]
//   case 0: pop edi; mov [esi+kind],0; mov [esi+next],<decided>; pop esi; ret
// Other cases set kind 1..4 and ask for a confirm dialog state instead.
constexpr const char* kDecidePattern =
    "56 8B F1 57 8B 4E ?? E8 ?? ?? ?? ?? 8B 4E ?? 6A 00 FF 70 ?? E8 ?? ?? ?? ?? 8B F8 8B CF 89 7E ?? "
    "E8 ?? ?? ?? ?? 83 F8 03 0F 87 ?? ?? ?? ?? FF 24 85 ?? ?? ?? ?? 5F C7 46 ?? 00 00 00 00 C7 46 ?? ?? 00 00 00 5E C3";
constexpr std::size_t kDecideLength = 70;

struct DecideSite {
    std::uint32_t mainline_off = 0;      // impl -> cursor line object
    std::uint32_t list_off = 0;          // impl -> ticket list (vector)
    std::uint32_t cursor_index_off = 0;  // cursor entry -> list index
    std::uint32_t item_off = 0;          // impl: decided item
    std::uint32_t kind_off = 0;          // impl: decided kind (0 = use as is)
    std::uint32_t next_off = 0;          // impl state machine: requested next state
    int decided_state = 0;               // impl state meaning "a ticket was decided"
    std::size_t cursor_call = 7, item_call = 20, hook = 12;
};

inline bool ParseDecideSite(const std::uint8_t* c, std::size_t n, DecideSite& out) {
    if (n < kDecideLength || !Match(c, n, kDecidePattern)) return false;
    out.mainline_off = c[6];
    out.list_off = c[14];
    out.cursor_index_off = c[19];
    out.item_off = c[31];
    out.kind_off = c[56];
    out.next_off = c[63];
    out.decided_state = c[64];
    return out.kind_off != out.item_off && out.list_off != out.mainline_off && out.decided_state > 0 &&
           out.decided_state < 0x40;
}

// "No ticket" button: mov ecx,[esi+list]; mov [esi+kind],0; call noneIndex;
//   mov ecx,[esi+list]; push 0; push eax; call item; push 1; mov [esi+item],eax
constexpr const char* kNonePattern =
    "8B 4E ?? C7 46 ?? 00 00 00 00 E8 ?? ?? ?? ?? 8B 4E ?? 6A 00 50 E8 ?? ?? ?? ?? 6A 01 89 46 ??";
constexpr std::size_t kNoneLength = 31;

struct NoneSite {
    std::uint32_t list_off = 0, kind_off = 0, item_off = 0;
    std::size_t none_index_call = 10, item_call = 21;
};

inline bool ParseNoneSite(const std::uint8_t* c, std::size_t n, NoneSite& out) {
    if (n < kNoneLength || !Match(c, n, kNonePattern) || c[2] != c[17]) return false;
    out.list_off = c[2];
    out.kind_off = c[5];
    out.item_off = c[30];
    return true;
}

// noneIndex(list) walks the item vector: ... add esi,<stride>; inc ebp; cmp esi,edi; jne
constexpr const char* kListWalkPattern =
    "53 55 56 8B 31 83 CB FF 57 8B 79 04 33 ED 3B F7 74 ?? 8B CE E8 ?? ?? ?? ?? 84 C0 0F 44 DD 83 C6 ?? 45 3B F7 75";

inline bool ParseListWalk(const std::uint8_t* c, std::size_t n, std::uint32_t& stride) {
    if (n < 39 || !Match(c, n, kListWalkPattern) || c[32] == 0 || c[32] >= 0x80) return false;
    stride = c[32];
    return true;
}

// PlayTicketSelect, on a decided ticket: mov ecx,[eax+4] (item); mov eax,[eax] (kind);
// mov edi,[ecx+<ticket id>]; cmp eax,4; ja
constexpr const char* kTicketIdPattern = "8B 48 04 8B 00 8B 79 ?? 83 F8 04 77";

inline bool ParseTicketIdSite(const std::uint8_t* c, std::size_t n, std::uint32_t& id_off) {
    if (n < 12 || !Match(c, n, kTicketIdPattern) || c[7] >= 0x80) return false;
    id_off = c[7];
    return true;
}

// Browse update (every frame while the list is shown), built from the decide
// site's offsets: mov ecx,[esi+mainline]; mov edi,eax; mov byte [esp+x],1; call cursor;
// mov ecx,[esi+list]; push 0; push [eax+index]; call item.  esi = impl there.
inline void BrowsePattern(const DecideSite& d, char* out, std::size_t size) {
    std::snprintf(out, size, "8B 4E %02X 8B F8 C6 44 24 ?? 01 E8 ?? ?? ?? ?? 8B 4E %02X 6A 00 FF 70 %02X E8",
                  d.mainline_off, d.list_off, d.cursor_index_off);
}
constexpr std::size_t BrowseCursorCall() { return 10; }
constexpr std::size_t BrowseItemCall() { return 23; }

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

// Result screen (PlayMusicResultAllObject::Impl), entry of the map step:
//   push esi; mov esi,ecx; push edi; cmp byte [esi+a],1; je skip; cmp byte [esi+b],1; je skip; mov edi,[g]
// `skip` (the game's own "no map screen" path):
//   mov eax,[esi]; mov ecx,esi; pop edi; mov dword [esi+next],<state after the map>; pop esi
// The first `je` becomes `jmp`: the map screen is never started.
constexpr const char* kMapSkipPattern = "56 8B F1 57 80 BE ?? ?? ?? ?? 01 74 ?? 80 BE ?? ?? ?? ?? 01 74 ?? 8B 3D";
// 2.55: the skip block is too far for a short first `je`; the second one is
// patched instead, the first falls through to it.
constexpr const char* kMapSkipFarPattern =
    "56 8B F1 57 80 BE ?? ?? ?? ?? 01 0F 84 ?? ?? ?? ?? 80 BE ?? ?? ?? ?? 01 74 ?? 8B 3D";
constexpr std::size_t kMapSkipLength = 28;  // enough for both

struct MapSkipSite {
    std::size_t branch = 0;      // offset of the `je` (0x74) to turn into `jmp` (0xEB)
    std::size_t target_rel = 0;  // skip block, relative to the site start
};

inline bool ParseMapSkipSite(const std::uint8_t* c, std::size_t n, MapSkipSite& out) {
    if (n >= kMapSkipLength && Match(c, n, kMapSkipFarPattern)) {
        if (17 + static_cast<std::size_t>(static_cast<std::uint32_t>(Imm32(c + 13))) != 26u + c[25]) return false;
        out.branch = 24;
        out.target_rel = 26 + c[25];
        return true;
    }
    if (n < 24 || !Match(c, n, kMapSkipPattern)) return false;
    if (c[13 + 7] != 0x74) return false;
    // both checks jump to the same place
    if (static_cast<std::size_t>(13 + c[12]) != static_cast<std::size_t>(22 + c[21])) return false;
    out.branch = 11;
    out.target_rel = 13 + c[12];
    return true;
}

inline bool IsMapSkipTarget(const std::uint8_t* c, std::size_t n, std::uint32_t next_off) {
    return n >= 13 && Match(c, n, "8B 06 8B CE 5F C7 46 ?? ?? 00 00 00 5E") && c[7] == next_off && c[8] != 0;
}

// Map progress screen (PlayMusicResultMapObject::Impl), its per-frame button update:
//   lea ecx,[esi+outer]; mov edi,eax; call get; cmp eax,3; je end
//   lea ecx,[esi+steps]; call get; cmp eax,2; je end
//   lea eax,[esp+x]; mov ecx,edi; push eax; call pressedButton; xor bl,bl
//   cmp byte [esi+skip_enabled],1          <- hooked here, esi = Impl
constexpr const char* kMapUpdatePattern =
    "8D 8E ?? ?? ?? ?? 8B F8 E8 ?? ?? ?? ?? 83 F8 03 0F 84 ?? ?? ?? ?? 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "83 F8 02 0F 84 ?? ?? ?? ?? 8D 44 24 ?? 8B CF 50 E8 ?? ?? ?? ?? 32 DB 80 BE ?? ?? ?? ?? 01";
constexpr std::size_t kMapUpdateLength = 63;

struct MapUpdateSite {
    std::uint32_t outer_off = 0;    // sequencer of the whole screen
    std::uint32_t steps_off = 0;    // sequencer of the animation steps
    std::uint32_t enabled_off = 0;  // "skip button usable" flag
    std::size_t outer_get_call = 0, steps_get_call = 0;
    std::size_t hook = 0;
};

inline std::uint32_t U32(const std::uint8_t* c) {
    return static_cast<std::uint32_t>(Imm32(c));
}

inline bool ParseMapUpdateSite(const std::uint8_t* c, std::size_t n, MapUpdateSite& out) {
    if (n < kMapUpdateLength || !Match(c, n, kMapUpdatePattern)) return false;
    out.outer_off = U32(c + 2);
    out.steps_off = U32(c + 24);
    out.enabled_off = U32(c + 58);
    if (out.outer_off == out.steps_off || out.outer_off >= 0x10000 || out.steps_off >= 0x10000 ||
        out.enabled_off >= 0x10000) {
        return false;
    }
    out.outer_get_call = 8;
    out.steps_get_call = 28;
    out.hook = 56;
    return true;
}

// The sequencers' "current step" getter: mov eax,[ecx+off]; ret
inline bool ParseStepGetter(const std::uint8_t* c, std::size_t n, std::uint32_t& off) {
    if (n < 4 || !Match(c, n, "8B 41 ?? C3") || c[2] >= 0x80) return false;
    off = c[2];
    return true;
}

// Same update, where the skip button's press is handled:
//   cmp byte [esp+x],1; mov eax,[esp+y]; jne next; cmp eax,[skipButtonId]; jne next
//   mov ecx,esi; call onSkipPressed; push 1; push skipButtonId
constexpr const char* kMapPressPattern =
    "80 7C 24 ?? 01 8B 44 24 ?? 75 ?? 3B 05 ?? ?? ?? ?? 75 ?? 8B CE E8 ?? ?? ?? ?? 6A 01 68";
constexpr std::size_t kMapPressLength = 29;
constexpr std::size_t kMapPressCall = 21;

inline bool ParseMapPressSite(const std::uint8_t* c, std::size_t n) {
    // the push and the compare name the same button id
    return n >= kMapPressLength + 4 && Match(c, n, kMapPressPattern) && U32(c + 13) == U32(c + 29);
}

// onSkipPressed (the game's own handler):
//   if ([esi+enabled]==1 && remaining(esi+debounce)==0 && [esi+pressed]==0) {
//       reset(esi+wait); ...; [esi+pressed]=1; sound; return 1 } return 0
constexpr const char* kMapSkipHandlerPattern =
    "53 56 8B F1 32 DB 80 BE ?? ?? ?? ?? 01 75 ?? 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 85 C0 75 ?? 38 86 ?? ?? ?? ?? "
    "75 ?? 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? C6 86 ?? ?? ?? ?? 01 E8 ?? ?? ?? ?? "
    "5E B0 01 5B C3";
constexpr std::size_t kMapSkipHandlerLength = 77;

struct MapSkipHandler {
    std::uint32_t enabled_off = 0;
    std::uint32_t pressed_off = 0;
    std::uint32_t debounce_off = 0;  // timer that delays the button after it appears
    std::size_t reset_call = 0;      // `call timerReset`
};

inline bool ParseMapSkipHandler(const std::uint8_t* c, std::size_t n, MapSkipHandler& out) {
    if (n < kMapSkipHandlerLength || !Match(c, n, kMapSkipHandlerPattern)) return false;
    out.enabled_off = U32(c + 8);
    out.debounce_off = U32(c + 17);
    out.pressed_off = U32(c + 32);
    if (U32(c + 62) != out.pressed_off || out.pressed_off == out.enabled_off) return false;
    if (out.enabled_off >= 0x10000 || out.pressed_off >= 0x10000 || out.debounce_off >= 0x10000) return false;
    out.reset_call = 44;
    return true;
}

// Attract screen intro (projView::AdvertiseLogoObject::Impl): a sequence of
// pages (warning, logos, ...) each shown for a duration from a table, card
// reading refused until the last one. Start of a page's wait:
//   push 3; lea ecx,[esi+seq]; call setStep
//   push dword [edi*4 + durations]        <- becomes `push 0` (+ nops)
//   lea ecx,[esi+timer]; call timerStart; pop ebp; pop ebx; pop edi; pop esi
// The pages still play their in / out animations.
constexpr const char* kIntroWaitPattern =
    "6A 03 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? FF 34 BD ?? ?? ?? ?? 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 5D 5B 5F 5E";
constexpr std::size_t kIntroWaitLength = 35;
constexpr std::size_t kIntroWaitPush = 13;
constexpr std::size_t kIntroWaitPushLength = 7;
constexpr std::uint8_t kIntroWaitPatched[kIntroWaitPushLength] = {0x6A, 0x00, 0x90, 0x90, 0x90, 0x90, 0x90};

inline bool ParseIntroWaitSite(const std::uint8_t* c, std::size_t n) {
    return n >= kIntroWaitLength && Match(c, n, kIntroWaitPattern);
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

// Index of `ticket` among the list's ticket ids, -1 when absent.
inline int FindTicket(const std::uint32_t* ids, std::size_t count, std::uint32_t ticket) {
    for (std::size_t i = 0; i < count; ++i) {
        if (ids[i] == ticket) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace ts::sites
