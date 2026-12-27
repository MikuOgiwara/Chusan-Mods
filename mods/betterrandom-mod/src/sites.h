#pragma once

// Game code shapes read by betterrandom, as pure byte checks so they are
// unit-tested against the real bytes of every supported build
// (tests/real_bytes.h). Nothing version-specific is stored.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace br::sites {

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

constexpr std::size_t kBuilderLength = 143;

struct BuilderSite {
    std::uint32_t index_arg = 0;  // index argument, from ebp
    std::int32_t list_local = 0;  // 2.55: where the frame keeps the list, from ebp; 0 = list in ebx
};

inline bool ParseBuilder(const std::uint8_t* c, std::size_t n, BuilderSite& out) {
    if (n < kBuilderLength) return false;
    if (Match(c, n, kBuilderPattern)) {
        out.index_arg = U32(c + 71);  // mov esi,[ebp+arg]
        out.list_local = 0;
        return true;
    }
    if (!Match(c, n, kBuilderSavedPattern) || c[61] < 0x80) return false;
    out.index_arg = U32(c + 74);  // mov ecx,[ebp+arg]
    out.list_local = static_cast<std::int8_t>(c[61]);
    return true;
}
constexpr std::uint8_t kGenreType = 4;    // type of the song folders (the game's draw: `cmp byte [type],4`)
constexpr std::uint8_t kRandomType = 0;   // type of the game's random category / tile
constexpr std::uint8_t kLevelType = 7;    // type of the LEVEL categories (`mov byte [ebp+x],7` in their builder)

// End of the LEVEL builder (inside it): mov ecx,[ebp-0xC]; mov fs:[0],ecx; pop...; ret 4
// Hooked at the `mov fs:[0],ecx`: ebx = list, ebp still the builder's frame.
constexpr const char* kBuilderEndPattern =
    "8B 4D F4 64 89 0D 00 00 00 00 59 5F 5E 5B 8B 8D ?? ?? ?? ?? 33 CD E8 ?? ?? ?? ?? 8D A5 ?? ?? ?? ?? 5D C2 04 00";
constexpr std::size_t kBuilderEndLength = 37;
constexpr std::size_t kBuilderEndHook = 3;

// In the LEVEL builder, the entry added to a category without songs - the
// game's own way to make and add an entry:
//   lea ecx,[ebp]; call Entry();                         (entry on the stack)
//   push index; push &type; push &b; push &a; mov ecx,list; call dummyMusic; push eax
//   lea ecx,[ebp]; call entry.init(music, &a, &b, &type, index)
//   push 1; lea ecx,[ebp]; call entry.setPlaceholder(1)
//   mov ecx,[list]; lea eax,[ebp]; push 0; push eax; add ecx,offset; call category.add(&entry, 0)
//   lea ecx,[ebp]; call ~Entry()
constexpr const char* kEntryPattern =
    "85 C0 0F 98 C0 84 C0 74 ?? 8D 4D 00 E8 ?? ?? ?? ?? FF 75 ?? 8D 45 ?? C6 45 ?? 07 50 8D 45 ?? C6 45 ?? 00 50 "
    "8D 45 ?? C6 45 ?? 00 50 8B ?? E8 ?? ?? ?? ?? 50 8D 4D 00 E8 ?? ?? ?? ?? 6A 01 8D 4D 00 E8 ?? ?? ?? ?? "
    "8B ?? 8D 45 00 6A 00 50 03 ?? E8 ?? ?? ?? ?? 8D 4D 00 E8";
constexpr std::size_t kEntryLength = 89;
constexpr std::size_t kEntryCtorCall = 12;
constexpr std::size_t kEntryDummyCall = 46;
constexpr std::size_t kEntryInitCall = 55;
constexpr std::size_t kEntryFlagCall = 65;
constexpr std::size_t kEntryAddCall = 80;
constexpr std::size_t kEntryDtorCall = 88;

// Category list builder, start (the list was just emptied):
//   mov ecx,esi; call ~Category; add esi,<category size>; cmp esi,ebx; jne loop
//   mov eax,[edi]; mov [edi+4],eax        <- hooked here, edi = list
constexpr const char* kListStartPattern = "8B CE E8 ?? ?? ?? ?? 83 C6 ?? 3B F3 75 ?? 8B 07 89 47 04 8B 35";
constexpr std::size_t kListStartLength = 21;
constexpr std::size_t kListStartHook = 14;

// Size of a category record (0x2C, 0x3C on 2.55), 0 when it makes no sense.
inline std::uint32_t CategorySize(const std::uint8_t* c, std::size_t n) {
    if (n < kListStartLength || !Match(c, n, kListStartPattern)) return 0;
    return c[9] >= 0x20 && c[9] < 0x80 && c[9] % 4 == 0 ? c[9] : 0;
}

// Category list builder, after its last category builder:
//   push ebx; mov ecx,edi; call buildLast
//   mov ecx,[ebp+x]; mov byte [ebp-4],1   <- hooked here, edi = list
constexpr const char* kListEndPattern = "53 8B CF E8 ?? ?? ?? ?? 8B 4D ?? C6 45 FC 01 85 C9 0F 84";
constexpr std::size_t kListEndLength = 19;
constexpr std::size_t kListEndHook = 8;

// Song select, a song was decided:
//   push 1; call refresh; cmp byte [esi+type],0   <- hooked here, esi = the screen
//   lea edi,[esi+cursorEntry]
// type 0 = the cursor is on a random tile.
constexpr const char* kDecidePattern = "6A 01 E8 ?? ?? ?? ?? 80 BE ?? ?? ?? ?? 00 8D BE ?? ?? ?? ??";
constexpr std::size_t kDecideLength = 20;
constexpr std::size_t kDecideHook = 7;

struct DecideSite {
    std::uint32_t type_off = 0;   // category type of the entry under the cursor, in the screen
    std::uint32_t entry_off = 0;  // that entry, in the screen
};

inline bool ParseDecideSite(const std::uint8_t* c, std::size_t n, DecideSite& out) {
    if (n < kDecideLength || !Match(c, n, kDecidePattern)) return false;
    out.type_off = U32(c + 9);
    out.entry_off = U32(c + 16);
    // the type is a field of the cursor entry
    return out.type_off >= out.entry_off && out.type_off - out.entry_off < 0x20 && out.type_off < 0x10000;
}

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
constexpr std::size_t kChangedTypeCall = 22;  // `call typeOf`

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

// Same function, what the game does after its own random draw: the drawn
// song (entry 0 of the cursor entry's category) becomes the cursor entry.
//   mov al,[edi+type]; test al,al; jne next; movzx ebx,byte [edi+x]
//   lea ecx,[ebp]; call Entry(); ...; push &entry; push 0; push 0; push [edi+category]
//   lea ecx,[esi+list]; call categoryOf; mov ecx,eax; call entryAt; cmp al,1; jne skip
//   lea eax,[ebp]; mov ecx,edi; push eax; call entry.assign; mov ecx,edi; call entry.refresh
constexpr const char* kFollowPattern =
    "8A 47 ?? 84 C0 75 ?? 0F B6 5F ?? 8D 4D 00 E8 ?? ?? ?? ?? 8D 45 00 C7 45 FC 00 00 00 00 50 6A 00 6A 00 "
    "FF 77 ?? 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 3C 01 75 ?? 8D 45 00 8B CF 50 "
    "E8 ?? ?? ?? ?? 8B CF E8";
constexpr std::size_t kFollowLength = 73;
constexpr std::size_t kFollowCategoryCall = 43;
constexpr std::size_t kFollowEntryAtCall = 50;
constexpr std::size_t kFollowAssignCall = 65;
constexpr std::size_t kFollowRefreshCall = 72;

struct FollowSite {
    std::uint32_t type_off = 0;  // category type, in an entry
    std::uint32_t difficulty_off = 0;  // difficulty, in an entry
    std::uint32_t list_off = 0;  // category list, in the screen
};

inline bool ParseFollowSite(const std::uint8_t* c, std::size_t n, FollowSite& out) {
    if (n < kFollowLength || !Match(c, n, kFollowPattern) || c[2] >= 0x80) return false;
    out.type_off = c[2];
    out.difficulty_off = c[10];
    out.list_off = U32(c + 39);
    return out.list_off < 0x10000 && c[10] < 0x80 && out.difficulty_off != out.type_off;
}

// Entry: "hidden in a category that only shows one type of entry?"
//   mov al,[ecx+type]; cmp al,[esp+4]; je no; cmp byte [ecx+always],0; jne no; mov al,1; ret 4
// `always` = shown whatever its type.
constexpr const char* kHiddenPattern = "8A 41 ?? 3A 44 24 04 74 0B 80 79 ?? 00 75 05 B0 01 C2 04 00";
constexpr std::size_t kHiddenLength = 20;

struct HiddenFn {
    std::uint32_t type_off = 0;
    std::uint32_t always_off = 0;
};

inline bool ParseHiddenFn(const std::uint8_t* c, std::size_t n, HiddenFn& out) {
    if (n < kHiddenLength || !Match(c, n, kHiddenPattern) || c[2] >= 0x80 || c[11] >= 0x80 || c[2] == c[11]) return false;
    out.type_off = c[2];
    out.always_off = c[11];
    return true;
}

// 2.55 has no such test: every entry is shown. The byte is still there, next to
// the placeholder one, and still 0 on the game's own random entries, so it only
// marks our tiles. From the two setters: mov al,[esp+4]; mov [ecx+field],al; ret 4
constexpr const char* kSetBytePattern = "8A 44 24 04 88 41 ?? C2 04 00";
constexpr std::size_t kSetByteLength = 10;

// Pattern of the setter of the byte after the one `c` sets.
inline bool NextBytePattern(const std::uint8_t* c, std::size_t n, char (&pattern)[32], std::uint32_t& off) {
    if (n < kSetByteLength || !Match(c, n, kSetBytePattern) || c[6] >= 0x7F) return false;
    off = c[6] + 1u;
    std::snprintf(pattern, sizeof(pattern), "8A 44 24 04 88 41 %02X C2 04 00", static_cast<unsigned>(off));
    return true;
}

// Sorting a category (thiscall on the category, sort mode on the stack), the
// shared tail of its cases: lea eax,[esp]; push eax; push [ecx+end]; push [ecx+begin]; call sortEntries
// sortEntries(begin, end, &compare) is cdecl; hooked at its entry.
constexpr const char* kSortPattern = "8D 04 24 50 FF 71 ?? FF 71 ?? E8 ?? ?? ?? ?? 83 C4 0C 59 C2 04 00";
constexpr std::size_t kSortLength = 22;
constexpr std::size_t kSortCall = 10;
constexpr std::uint32_t kSortEndArg = 8;  // from esp at the entry: second argument

struct SortSite {
    std::uint32_t begin_off = 0;  // entries of a category
    std::uint32_t end_off = 0;
};

inline bool ParseSortSite(const std::uint8_t* c, std::size_t n, SortSite& out) {
    if (n < kSortLength || !Match(c, n, kSortPattern) || c[6] >= 0x80 || c[9] >= 0x80 || c[6] == c[9]) return false;
    out.end_off = c[6];
    out.begin_off = c[9];
    return true;
}

// The game's entryAt(index, offset, out): ... imul eax,edi,<entry size>; add eax,[esi+begin]; push eax; call assign
constexpr const char* kEntrySizePattern = "69 C7 ?? ?? ?? ?? 03 46 ?? 50 E8";
constexpr std::size_t kEntrySizeLength = 11;
constexpr std::size_t kEntryAtSpan = 0x80;

// Finds the entry size in the first bytes of entryAt, 0 when not there.
inline std::uint32_t FindEntrySize(const std::uint8_t* c, std::size_t n) {
    for (std::size_t i = 0; i + kEntrySizeLength <= n; ++i) {
        if (Match(c + i, n - i, kEntrySizePattern)) {
            const std::uint32_t size = U32(c + i + 2);
            return size >= 0x80 && size <= 0x400 ? size : 0;
        }
    }
    return 0;
}

// The end a sort must stop at so our tile, kept last, never moves: one entry
// earlier when the last entry is our tile. `last_type` / `last_always` = the
// two bytes of the last entry.
inline std::uint32_t SortEnd(std::uint32_t begin, std::uint32_t end, std::uint32_t entry_size, std::uint8_t last_type,
                             std::uint8_t last_always) {
    if (end < begin + entry_size) return end;
    return last_type == kRandomType && last_always == 1 ? end - entry_size : end;
}

// Song select, where the cursor goes when the screen comes back (esi = list):
//   lea eax,[ebp+entry]; mov ecx,esi; push eax; lea eax,[ebp+category]; push eax; ...
//   call findLastSelection(..., &category, &entry)
//   mov al,[ebp+x]; cmp al,5              <- hooked here: the two results are in the frame
constexpr const char* kRestorePattern =
    "8D 45 ?? 8B CE 50 8D 45 ?? 50 FF 75 ?? 0F B6 87 ?? ?? ?? ?? FF 75 ?? 50 FF 75 ?? 8D 45 ?? 50 FF 75 ?? "
    "8D 45 ?? 50 E8 ?? ?? ?? ?? 8A 45 ?? 3C 05";
constexpr std::size_t kRestoreLength = 48;
constexpr std::size_t kRestoreHook = 43;
// 2.55: screen in ebx, list = ebx + offset
constexpr const char* kRestoreEbxPattern =
    "8D 45 ?? 50 8D 45 ?? 50 FF B5 ?? ?? ?? ?? 0F B6 83 ?? ?? ?? ?? FF B5 ?? ?? ?? ?? 50 FF 75 ?? 8D 45 ?? 50 FF 75 ?? "
    "8D 45 ?? 56 50 8D 83 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 8A 45 ?? 3C 05";
constexpr std::size_t kRestoreEbxLength = 61;
constexpr std::size_t kRestoreEbxHook = 56;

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

// Entry difficulty setters (thiscall, ecx = entry, a pointer to the wanted
// difficulty on the stack) - the game has a family of them (set, raise, lower
// ...), all with the same start:
//   push ecx; push esi; push edi; mov esi,ecx; call difficultyCount
//   mov edi,[esp+0x10]; cmp [edi],al; jb valid; ...; xor al,al; ...; ret 4     (not a difficulty: nothing set)
// Hooked at their entry: for our tile the pointer is replaced by one to a
// value that is not a difficulty, so the game's own check leaves the tile as is.
constexpr const char* kSetDifficultyPattern =
    "51 56 57 8B F1 E8 ?? ?? ?? ?? 8B 7C 24 10 38 07 72 08 5F 32 C0 5E 59 C2 04 00 53 8D 44 24 14 8B CE 50 E8";
constexpr std::size_t kSetDifficultyLength = 35;
constexpr std::uint32_t kSetDifficultyArg = 4;     // from esp at the entry
constexpr std::size_t kMaxSetDifficulty = 8;       // how many such setters are accepted (6 on 2.47 / 2.50)
constexpr std::uint8_t kNoDifficulty = 0xFF;       // never below the difficulty count

// Song select, the level / difficulty buttons (ebx = the screen, ebp = cursor entry):
//   cmp al,1; jne out; cmp byte [ebp+type],7   <- hooked here
//   push esi; jne changeDifficulty; lea esi,[ebx+options] ... (change the LEVEL filter)
// On an entry of the LEVEL category (type 7) the buttons move the level,
// on anything else the difficulty.
constexpr const char* kButtonsPattern = "3C 01 0F 85 ?? ?? ?? ?? 80 7D ?? 07 56 0F 85 ?? ?? ?? ?? 8D B3";
constexpr std::size_t kButtonsLength = 21;
constexpr std::size_t kButtonsHook = 8;

inline bool ParseButtonsSite(const std::uint8_t* c, std::size_t n, std::uint32_t& type_off) {
    if (n < kButtonsLength || !Match(c, n, kButtonsPattern) || c[10] >= 0x80 || c[11] != kLevelType) return false;
    type_off = c[10];
    return true;
}

// Song tile drawing, the frame of the tile (esi = the tile's data, starting
// with a copy of its entry; bl = the entry's difficulty, clamped):
//   cmp bl,al; jb ok; call difficultyCount; dec al; mov bl,al
//   mov ecx,[esi+view]                    <- hooked here: bl = pattern of the frame cast
//   push 0; movzx eax,bl; push eax; push [esi+cast]; push [esi+id]; call setPattern
constexpr const char* kFramePattern =
    "3A D8 72 09 E8 ?? ?? ?? ?? FE C8 8A D8 8B 8E ?? ?? ?? ?? 6A 00 0F B6 C3 50 FF B6 ?? ?? ?? ?? FF B6 ?? ?? ?? ?? E8";
constexpr std::size_t kFrameLength = 38;
constexpr std::size_t kFrameHook = 13;

// Categories that get a random tile, by category type (config `categories`):
// 4 = song folders (genre / version / name), 7 = LEVEL, 8 = WORLD'S END,
// 12 = ULTIMA. Courses, favourites and the other special categories are not
// in the default list. Never the random category itself (type 0).
constexpr const char* kDefaultCategories = "4,7,8,12";

struct TypeSet {
    bool wanted[256] = {};
};

// "4,7,12" -> set. Anything that is not a number between 1 and 254 is skipped.
inline TypeSet ParseTypeList(const char* text) {
    TypeSet out;
    for (const char* p = text; *p;) {
        if (*p < '0' || *p > '9') {
            ++p;
            continue;
        }
        unsigned value = 0;
        while (*p >= '0' && *p <= '9') {
            value = value < 1000 ? value * 10 + static_cast<unsigned>(*p - '0') : 1000;
            ++p;
        }
        if (value >= 1 && value <= 254) out.wanted[value] = true;
    }
    return out;
}

inline bool WantsTile(const TypeSet& set, std::uint8_t category_type) {
    return category_type != kRandomType && category_type != 0xFF && set.wanted[category_type];
}

// Picks one of `count` candidates from a 32-bit random value.
inline std::uint32_t PickIndex(std::uint32_t random, std::uint32_t count) {
    return count ? random % count : 0;
}

}  // namespace br::sites
