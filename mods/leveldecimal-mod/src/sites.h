#pragma once

// Game code shapes read by leveldecimal, as pure byte checks so they are
// unit-tested against the real bytes of every supported build
// (tests/real_bytes.h). Nothing version-specific is stored.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ld::sites {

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

// Song select, the builder of the LEVEL category (thiscall, list in ecx,
// category index on the stack): entries get the category type 7 and the
// songs are taken from the level filter option 0x16.
constexpr const char* kBuilderPattern =
    "55 8D AC 24 ?? ?? ?? ?? 81 EC ?? ?? ?? ?? 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC ?? A1 ?? ?? ?? ?? "
    "33 C5 89 85 ?? ?? ?? ?? 53 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B D9 A1 ?? ?? ?? ?? 8B 53 04 2B 13 8B B5 "
    "?? ?? ?? ?? 89 45 ?? B8 E9 A2 8B 2E F7 EA 89 75 ?? C1 FA 03 8B C2 C1 E8 1F 03 C2 3B F0 72 ?? 8D 46 01 50 "
    "E8 ?? ?? ?? ?? 8B 0B 6B F6 2C 03 CE 89 75 ?? E8 ?? ?? ?? ?? 8B 0B 6A 01 03 CE C6 45 ?? 07 C7 45 ?? 16 00 00 00";
// 2.55: the same builder, list in edi and saved in its frame, bigger category records.
constexpr const char* kBuilderSavedPattern =
    "55 8D AC 24 ?? ?? ?? ?? 81 EC ?? ?? ?? ?? 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC ?? A1 ?? ?? ?? ?? "
    "33 C5 89 85 ?? ?? ?? ?? 53 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 89 7D ?? A1 ?? ?? ?? ?? 8B 77 04 2B 37 "
    "8B 8D ?? ?? ?? ?? 89 45 ?? B8 89 88 88 88 F7 EE";
constexpr std::size_t kBuilderSpan = 0x400;  // the sites below are inside the builder

// In the builder, the selected level filter:
//   mov ecx,[options]; call optionsOf; mov edi,eax; mov ecx,[edi+idx]; mov [ebp+x],ecx; call count; cmp [ebp+x],eax; jae
constexpr const char* kOptionPattern =
    "8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B ?? 8B ?? ?? 89 4D ?? E8 ?? ?? ?? ?? 39 45 ?? 0F 83";
constexpr std::size_t kOptionLength = 29;

struct OptionSite {
    std::uint32_t holder = 0;       // address of the pointer given to optionsOf
    std::size_t options_call = 0;   // `call optionsOf`
    std::uint32_t index_off = 0;    // selected level filter, in the options
};

inline bool ParseOptionSite(const std::uint8_t* c, std::size_t n, OptionSite& out) {
    if (n < kOptionLength || !Match(c, n, kOptionPattern) ||
        !(c[12] == 0xF8 && c[14] == 0x4F || c[12] == 0xF0 && c[14] == 0x4E) || c[15] >= 0x80 || c[18] != c[26]) return false;
    out.holder = U32(c + 2);
    out.options_call = 6;
    out.index_off = c[15];
    return true;
}

// In the builder, the songs of the filter's level range:
//   push eax; lea ecx,[ebp+x]; call maxOf; push eax; lea ecx,[ebp+x]; call minOf; push eax; call collect
constexpr const char* kRangePattern =
    "50 8D 4D ?? E8 ?? ?? ?? ?? 50 8D 4D ?? E8 ?? ?? ?? ?? 50 E8 ?? ?? ?? ?? 8B 75 ?? 83 C4 0C 8B 7D ?? 3B F7 74";
constexpr std::size_t kRangeLength = 36;
constexpr std::size_t kRangeMaxCall = 4;
constexpr std::size_t kRangeMinCall = 13;

inline bool ParseRangeSite(const std::uint8_t* c, std::size_t n) {
    return n >= kRangeLength && Match(c, n, kRangePattern) && c[3] == c[12];  // same filter index for both
}

// A field getter of the level filter table (records of 36 bytes):
//   idx = *ecx; t = [table]; if (idx < (t.end - t.begin) / 36) return t.begin[idx].field; return 0
constexpr const char* kGetterPattern =
    "56 8B 31 B8 39 8E E3 38 57 8B 3D ?? ?? ?? ?? 8B 4F ?? 2B 4F ?? F7 E9 C1 FA 03 8B C2 C1 E8 1F 03 C2 3B F0 "
    "73 ?? 8B 47 ?? 8D 0C F6 5F 5E 8B 44 88 ?? C3";
constexpr std::size_t kGetterLength = 50;
constexpr std::uint32_t kRecordSize = 36;  // fixed by the getter's own arithmetic (pattern)

struct Getter {
    std::uint32_t table = 0;      // address of the table pointer
    std::uint32_t begin_off = 0;  // records, in the table
    std::uint32_t end_off = 0;
    std::uint32_t field_off = 0;  // field, in a record
};

inline bool ParseGetter(const std::uint8_t* c, std::size_t n, Getter& out) {
    if (n < kGetterLength || !Match(c, n, kGetterPattern)) return false;
    if (c[20] != c[39] || c[17] == c[20] || c[17] >= 0x80 || c[20] >= 0x80 || c[48] >= kRecordSize) return false;
    out.table = U32(c + 11);
    out.end_off = c[17];
    out.begin_off = c[20];
    out.field_off = c[48];
    return true;
}

// In the builder, the branch taken when the category has no song (a
// placeholder entry is added):
//   test eax,eax; sets al; test al,al; je filled; lea ecx,[ebp]; call init
//   push [ebp+x]              <- hooked here: only reached for an empty category
constexpr const char* kEmptyPattern =
    "85 C0 0F 98 C0 84 C0 74 ?? 8D 4D 00 E8 ?? ?? ?? ?? FF 75 ?? 8D 45 ?? C6 45 ?? 07 50";
constexpr std::size_t kEmptyLength = 28;
constexpr std::size_t kEmptyHook = 17;

// Category list builder, around the LEVEL category:
//   inc ebx; push ebx; mov ecx,edi; call buildLevel; inc ebx; mov ecx,edi; push ebx; call buildNext; inc ebx
// ebx = next category index, edi = list.
constexpr const char* kListPattern = "43 53 8B CF E8 ?? ?? ?? ?? 43 8B CF 53 E8 ?? ?? ?? ?? 43 80 7D ?? 00 75";
constexpr std::size_t kListLength = 24;
constexpr std::size_t kListLevelCall = 4;
constexpr std::size_t kListNextCall = 13;
constexpr std::size_t kListNextReturn = 18;

// Song select, after the level filter changed:
//   push ecx; push esi; mov esi,ecx; lea eax,[esp+7]; push edi; push [esi+current]; lea ecx,[esi+list]; push eax
//   call typeOf; cmp byte [eax],7; jne done; lea ecx,[esi+list]; call rebuildLevel; ...
constexpr const char* kChangedPattern =
    "51 56 8B F1 8D 44 24 07 57 FF B6 ?? ?? ?? ?? 8D 8E ?? ?? ?? ?? 50 E8 ?? ?? ?? ?? 80 38 07 75 ?? "
    "8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 6A 00 FF B6 ?? ?? ?? ?? 8B CE E8 ?? ?? ?? ?? 6A 01 8B CE E8";
// 2.55: one more argument to the call after the rebuild; same offsets before it
constexpr const char* kChangedTwoArgsPattern =
    "51 56 8B F1 8D 44 24 07 57 FF B6 ?? ?? ?? ?? 8D 8E ?? ?? ?? ?? 50 E8 ?? ?? ?? ?? 80 38 07 75 ?? "
    "8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 6A 00 6A 00 FF B6 ?? ?? ?? ?? 8B CE E8 ?? ?? ?? ?? 6A 01 8B";
constexpr std::size_t kChangedLength = 63;

struct ChangedSite {
    std::uint32_t current_off = 0;  // index of the category on screen
    std::uint32_t list_off = 0;     // category list
    std::size_t rebuild_call = 0;   // `call rebuildLevel`
};

inline bool ParseChangedSite(const std::uint8_t* c, std::size_t n, ChangedSite& out) {
    if (n < kChangedLength || !(Match(c, n, kChangedPattern) || Match(c, n, kChangedTwoArgsPattern))) return false;
    out.current_off = U32(c + 11);
    out.list_off = U32(c + 17);
    if (U32(c + 34) != out.list_off || out.current_off >= 0x10000 || out.list_off >= 0x10000) return false;
    out.rebuild_call = 38;
    return true;
}

// Level values are the chart constant x100 (14.3 = 1430). `tenths` = the
// constant x10 (143): the range of that single decimal.
inline std::uint32_t DecimalMin(int tenths) { return static_cast<std::uint32_t>(tenths) * 10u; }
inline std::uint32_t DecimalMax(int tenths) { return static_cast<std::uint32_t>(tenths) * 10u + 9u; }

// Song select, the level / difficulty buttons (thiscall on the screen, a
// pointer to the button pressed on the stack), its start:
//   sub esp,0x14; mov eax,[g]; push ebx; push ebp; push edi; mov edi,[esp+0x24]; mov ebx,ecx
//   mov [esp+0x14],eax; mov edi,[edi]; lea ebp,[ebx+cursorEntry]; cmp edi,<up>; sete al
// Hooked at its entry: ecx = the screen, [esp+4] = &button.
constexpr const char* kButtonsPattern =
    "83 EC 14 A1 ?? ?? ?? ?? 53 55 57 8B 7C 24 24 8B D9 89 44 24 14 8B 3F 8D AB ?? ?? ?? ?? 83 FF ?? 0F 94 C0 "
    "0F B6 C0 50 55 E8";
constexpr std::size_t kButtonsLength = 41;
constexpr std::uint32_t kButtonsArg = 4;  // from esp at the entry

struct ButtonsSite {
    std::uint32_t up = 0;  // value of the "level +" button; anything else is "level -"
};

inline bool ParseButtonsSite(const std::uint8_t* c, std::size_t n, ButtonsSite& out) {
    if (n < kButtonsLength || !Match(c, n, kButtonsPattern) || c[31] >= 0x80) return false;
    out.up = c[31];
    return true;
}

// Song select, "can the level buttons move the level?" for an entry of the
// LEVEL category (esi = the screen):
//   cmp byte [esp+0x10],0                 <- hooked here
//   lea eax,[esp+0xC]; mov dword [esp+0xC],0x16; lea ecx,[esi+options]; jne up
//   push 1; push eax; call atFirstFilter ... / up: push eax; call atLastFilter
// `options` = the screen's working copy of the play options; this check reads
// the level filter from it, and the buttons handler reloads it before using it.
constexpr const char* kCanMovePattern =
    "80 7C 24 10 00 8D 44 24 0C C7 44 24 0C 16 00 00 00 8D 8E ?? ?? ?? ?? 75 ?? 6A 01 50 E8";
// 2.55: one more register saved and the screen in edi, same offsets
constexpr const char* kCanMoveEdiPattern =
    "80 7C 24 14 00 8D 44 24 10 C7 44 24 10 16 00 00 00 8D 8F ?? ?? ?? ?? 75 ?? 6A 01 50 E8";
constexpr std::size_t kCanMoveLength = 29;

struct CanMoveSite {
    std::uint32_t options_off = 0;  // working copy of the options, in the screen
    bool screen_in_edi = false;
};

inline bool ParseCanMoveSite(const std::uint8_t* c, std::size_t n, CanMoveSite& out) {
    if (n < kCanMoveLength) return false;
    out.screen_in_edi = Match(c, n, kCanMoveEdiPattern);
    if (!out.screen_in_edi && !Match(c, n, kCanMovePattern)) return false;
    out.options_off = U32(c + 19);
    return out.options_off < 0x10000;
}

// A filter index that is neither the first nor the last one of the table:
// with it both level buttons are lit.
inline std::uint32_t MiddleFilter(std::uint32_t count) {
    return count >= 3 ? count / 2 : 0;
}

// In the builder, the category name (shown in the category header):
//   lea ecx,[ebp+x]; call textOf; push eax; lea ecx,[ebp+y]; call string(const char*); mov ecx,[ebx]
constexpr const char* kNamePattern = "8D 4D ?? E8 ?? ?? ?? ?? 50 8D 8D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 0B";
constexpr const char* kNameEdiPattern = "8D 4D ?? E8 ?? ?? ?? ?? 50 8D 8D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 0F";  // 2.55
constexpr std::size_t kNameLength = 22;
constexpr std::size_t kNameTextCall = 3;

// The table's text getter: like the field getters, then
//   lea ecx,[idx*8+k]; add ecx,idx; ...; lea ecx,[begin+ecx*4]; jmp poolString
// = poolString(&record.text), the field holding an offset into a string pool.
constexpr const char* kTextGetterPattern =
    "56 8B 31 B8 39 8E E3 38 57 8B 3D ?? ?? ?? ?? 8B 4F ?? 2B 4F ?? F7 E9 C1 FA 03 8B C2 C1 E8 1F 03 C2 3B F0 "
    "73 ?? 8B 47 ?? 8D 0C F5 ?? ?? ?? ?? 03 CE 5F 5E 8D 0C 88 E9";
constexpr std::size_t kTextGetterLength = 55;

inline bool ParseTextGetter(const std::uint8_t* c, std::size_t n, Getter& out) {
    if (n < kTextGetterLength || !Match(c, n, kTextGetterPattern)) return false;
    const std::uint32_t words = U32(c + 43);
    if (c[20] != c[39] || c[17] == c[20] || words >= kRecordSize / 4) return false;
    out.table = U32(c + 11);
    out.end_off = c[17];
    out.begin_off = c[20];
    out.field_off = words * 4;
    return true;
}

// Name of our category: the game's own name up to its last space, then the
// decimal ("LEVEL 14+" -> "LEVEL 14.3").
inline void DecimalName(const char* game_name, int tenths, char* out, std::size_t size) {
    std::size_t prefix = 0;
    for (std::size_t i = 0; game_name[i]; ++i) {
        if (game_name[i] == ' ') prefix = i + 1;
    }
    if (prefix + 8 > size) prefix = 0;
    std::memcpy(out, game_name, prefix);
    std::size_t o = prefix;
    char digits[8];
    int n = 0, whole = tenths / 10;
    do {
        digits[n++] = static_cast<char>('0' + whole % 10);
        whole /= 10;
    } while (whole && n < 4);
    while (n) out[o++] = digits[--n];
    out[o++] = '.';
    out[o++] = static_cast<char>('0' + tenths % 10);
    out[o] = 0;
}

// Which filter the LEVEL category takes for a decimal: the whole level's
// filter while its range holds the decimal, else the one above it ("14+").
// `mins` / `maxs` = the table's ranges (x100), max 0 = unused record.
inline int FilterFor(const std::uint32_t* mins, const std::uint32_t* maxs, std::size_t count, int tenths) {
    const std::uint32_t value = DecimalMin(tenths), whole = static_cast<std::uint32_t>(tenths / 10) * 100u;
    int base = -1;
    for (std::size_t i = 0; i < count; ++i) {
        if (maxs[i] && mins[i] == whole) {
            base = static_cast<int>(i);
            break;
        }
    }
    if (base < 0 || value <= maxs[base]) return base;
    for (std::size_t i = 0; i < count; ++i) {
        if (maxs[i] && mins[i] > whole && mins[i] <= value && value <= maxs[i]) return static_cast<int>(i);
    }
    return base;
}

// The decimal shown next to a LEVEL category whose range starts at
// `level_min` (x100): kept when it is already in the same whole level.
inline int SyncTenths(int tenths, std::uint32_t level_min) {
    const int whole = static_cast<int>(level_min / 100u);
    return tenths / 10 == whole ? tenths : whole * 10;
}

// ---- back on our category after a song ----------------------------------
// When song select comes back, the game looks for the last selection through
// the categories and takes the first one that holds it: for a song decided on
// our category, that is the game's LEVEL category, which comes first.
//
// The patterns below leave wildcards where another mod (betterrandom) may
// already have a hook, and our own hooks sit a few instructions later.

// "A song was decided" (esi = the screen):
//   push 1; call refresh; cmp byte [esi+type],0; lea edi,[esi+cursorEntry]
//   movzx eax,byte [edi+4]; mov ebx,[abs]     <- hooked here
constexpr const char* kDecidePattern =
    "6A 01 E8 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 8D BE ?? ?? ?? ?? 0F B6 47 04 8B 1D ?? ?? ?? ?? 88 45 ?? 89 5D";
constexpr std::size_t kDecideLength = 35;
constexpr std::size_t kDecideHook = 20;

// "Where does the cursor go" (esi = the list):
//   lea eax,[ebp+entry]; ...; lea eax,[ebp+category]; ...; call findLastSelection
//   mov al,[ebp+x]; cmp al,5; je +6; mov [edi+..],al
//   mov eax,[edi+..]                           <- hooked here: both results are in the frame
constexpr const char* kRestorePattern =
    "8D 45 ?? 8B CE 50 8D 45 ?? 50 FF 75 ?? 0F B6 87 ?? ?? ?? ?? FF 75 ?? 50 FF 75 ?? 8D 45 ?? 50 FF 75 ?? "
    "8D 45 ?? 50 E8 ?? ?? ?? ?? ?? ?? ?? ?? ?? 74 06 88 87 ?? ?? ?? ?? 8B 87 ?? ?? ?? ?? 33 F6 8B 8F";
constexpr std::size_t kRestoreLength = 66;
constexpr std::size_t kRestoreHook = 56;
// 2.55: screen in ebx, list = ebx + offset
constexpr const char* kRestoreEbxPattern =
    "8D 45 ?? 50 8D 45 ?? 50 FF B5 ?? ?? ?? ?? 0F B6 83 ?? ?? ?? ?? FF B5 ?? ?? ?? ?? 50 FF 75 ?? 8D 45 ?? 50 FF 75 ?? "
    "8D 45 ?? 56 50 8D 83 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? ?? ?? ?? ?? ?? 74 06 88 83 ?? ?? ?? ?? "
    "8B 83 ?? ?? ?? ?? 33 F6 8B 8B";
constexpr std::size_t kRestoreEbxLength = 79;
constexpr std::size_t kRestoreEbxHook = 69;

struct RestoreSite {
    std::int32_t category_local = 0;  // found category index, from ebp
    std::int32_t entry_local = 0;     // found entry index in it, from ebp
    std::uint32_t list_off = 0;       // 2.55: list = ebx + this; 0 = list in esi
    std::size_t hook = 0;
};

inline bool ParseRestoreSite(const std::uint8_t* c, std::size_t n, RestoreSite& out) {
    const bool ebx = n >= kRestoreEbxLength && Match(c, n, kRestoreEbxPattern);
    if (!ebx && (n < kRestoreLength || !Match(c, n, kRestorePattern))) return false;
    const std::uint8_t entry = c[2], category = c[ebx ? 6 : 8];  // entry pushed first: last argument
    if (entry < 0x80 || category < 0x80 || entry == category) return false;
    out.entry_local = static_cast<std::int8_t>(entry);
    out.category_local = static_cast<std::int8_t>(category);
    out.list_off = ebx ? U32(c + 45) : 0;
    out.hook = ebx ? kRestoreEbxHook : kRestoreHook;
    return out.list_off < 0x10000;
}

// A category's entries, from the shared tail of its sort:
//   lea eax,[esp]; push eax; push [ecx+end]; push [ecx+begin]; call sortEntries
constexpr const char* kSortPattern = "8D 04 24 50 FF 71 ?? FF 71 ?? E8 ?? ?? ?? ?? 83 C4 0C 59 C2 04 00";
constexpr std::size_t kSortLength = 22;

struct EntriesSite {
    std::uint32_t begin_off = 0, end_off = 0;  // in a category
};

inline bool ParseSortSite(const std::uint8_t* c, std::size_t n, EntriesSite& out) {
    if (n < kSortLength || !Match(c, n, kSortPattern) || c[6] >= 0x80 || c[9] >= 0x80 || c[6] == c[9]) return false;
    out.end_off = c[6];
    out.begin_off = c[9];
    return true;
}

// An entry's fields and the game's entryAt, from what the game does after its
// own random draw:  mov al,[edi+type]; ...; movzx ebx,byte [edi+difficulty]; ...
//   push [edi+category]; lea ecx,[esi+list]; call categoryOf; mov ecx,eax; call entryAt
constexpr const char* kFollowPattern =
    "8A 47 ?? 84 C0 75 ?? 0F B6 5F ?? 8D 4D 00 E8 ?? ?? ?? ?? 8D 45 00 C7 45 FC 00 00 00 00 50 6A 00 6A 00 "
    "FF 77 ?? 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 3C 01 75 ?? 8D 45 00 8B CF 50 "
    "E8 ?? ?? ?? ?? 8B CF E8";
constexpr std::size_t kFollowLength = 73;
constexpr std::size_t kFollowEntryAtCall = 50;

inline bool ParseFollowSite(const std::uint8_t* c, std::size_t n, std::uint32_t& difficulty_off) {
    if (n < kFollowLength || !Match(c, n, kFollowPattern) || c[10] >= 0x80) return false;
    difficulty_off = c[10];
    return true;
}

// entryAt: ... imul eax,edi,<entry size>; add eax,[esi+begin]; push eax; call assign
constexpr const char* kEntrySizePattern = "69 C7 ?? ?? ?? ?? 03 46 ?? 50 E8";
constexpr std::size_t kEntryAtSpan = 0x80;

inline std::uint32_t FindEntrySize(const std::uint8_t* c, std::size_t n) {
    for (std::size_t i = 0; i + 11 <= n; ++i) {
        if (Match(c + i, n - i, kEntrySizePattern)) {
            const std::uint32_t size = U32(c + i + 2);
            return size >= 0x80 && size <= 0x400 ? size : 0;
        }
    }
    return 0;
}

// Size of a category record in the list (0x2C, 0x3C on 2.55), from the loop that
// destroys them: mov ecx,esi; call ~Category; add esi,<size>; cmp esi,ebx; jne loop; mov eax,[edi]; mov [edi+4],eax
// The last instructions are wildcards: betterrandom hooks them.
constexpr const char* kCategorySizePattern = "8B CE E8 ?? ?? ?? ?? 83 C6 ?? 3B F3 75 ?? ?? ?? ?? ?? ?? 8B 35 ?? ?? ?? ?? 8B 0D";
constexpr std::size_t kCategorySizeLength = 27;

inline std::uint32_t CategorySize(const std::uint8_t* c, std::size_t n) {
    if (n < kCategorySizeLength || !Match(c, n, kCategorySizePattern)) return 0;
    return c[9] >= 0x20 && c[9] < 0x80 && c[9] % 4 == 0 ? c[9] : 0;
}

// Index of the entry of `entries` (count x entry_size bytes) that is the same
// chart - music id (first dword) and difficulty - as `wanted`; -1 if absent.
inline int FindChart(const std::uint8_t* entries, std::size_t count, std::size_t entry_size, std::uint32_t difficulty_off,
                     std::uint32_t music, std::uint8_t difficulty) {
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t* e = entries + i * entry_size;
        if (U32(e) == music && e[difficulty_off] == difficulty) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace ld::sites
