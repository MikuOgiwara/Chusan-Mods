#include "sites.h"
#include "skin.h"

#include <chusan/modapi.h>

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

constexpr const char* kModName = "betterrandom_mod";

using EntryFn = void(__thiscall*)(void* entry);
using DummyMusicFn = int(__thiscall*)(void* list);
using EntryInitFn = void(__thiscall*)(void* entry, int music, std::uint8_t* a, std::uint8_t* b, std::uint8_t* type,
                                      std::uint32_t category);
using EntryFlagFn = void(__thiscall*)(void* entry, char placeholder);
using CategoryAddFn = int(__thiscall*)(void* category, void* entry, int flag);
using TypeOfFn = std::uint8_t*(__thiscall*)(void* list, std::uint8_t* out, std::uint32_t index);
using CategoryOfFn = void*(__thiscall*)(void* list, std::uint32_t index);
using EntryAtFn = char(__thiscall*)(void* category, int index, int offset, void* out);
using EntryAssignFn = void(__thiscall*)(void* entry, void* from);

const ModAPI* g_api = nullptr;
bool g_trace = false;

// the game's own functions, from its code
EntryFn g_entry_ctor = nullptr, g_entry_dtor = nullptr;
DummyMusicFn g_dummy_music = nullptr;
EntryInitFn g_entry_init = nullptr;
EntryFlagFn g_entry_flag = nullptr;
CategoryAddFn g_category_add = nullptr;
TypeOfFn g_type_of = nullptr;
br::sites::BuilderSite g_builder;
std::uint32_t g_category_size = 0;
CategoryOfFn g_category_of = nullptr;
EntryAtFn g_entry_at = nullptr;
EntryAssignFn g_entry_assign = nullptr;
EntryFn g_entry_refresh = nullptr;
br::sites::DecideSite g_decide;
br::sites::FollowSite g_follow;
br::sites::HiddenFn g_hidden;
std::uint32_t g_cursor_off = 0;      // cursor entry, in the screen
std::uint32_t g_entry_size = 0;
br::sites::SortSite g_entries;       // entries of a category
br::sites::RestoreSite g_restore;
int g_tile_difficulty = 5;           // difficulty of our tiles (config)
bool g_refused_logged = false;
br::sites::TypeSet g_categories;     // category types that get a tile (config)
bool g_custom_tile = true;           // our own frame on the tiles
bool g_lock_difficulty = true;       // the game cannot change it
std::uintptr_t g_borrowed_type = 0;   // a tile copy whose type byte was lent to the game (see OnButtons)
int g_return_to = -1;                // category whose tile was last decided: the cursor comes back on it
br::sites::ChangedSite g_screen;     // current category and list, in the screen

std::uintptr_t g_building = 0;       // list being fully rebuilt
std::uint32_t g_random = 0;          // xorshift state

alignas(16) std::uint8_t g_entry[0x400];  // room for one game entry (0x11C bytes on 2.47 / 2.50)

void Log(const char* fmt, int a = 0, int b = 0) {
    char msg[200];
    std::snprintf(msg, sizeof(msg), fmt, a, b);
    g_api->log(kModName, msg);
}

bool Read(std::uintptr_t va, void* out, std::size_t n) {
    return g_api->read_memory(reinterpret_cast<const void*>(va), out, static_cast<std::uint32_t>(n));
}

std::uint32_t Get32(std::uintptr_t va) {
    std::uint32_t v = 0;
    Read(va, &v, 4);
    return v;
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

std::uintptr_t CallTarget(std::uintptr_t call) {
    std::uint8_t op = 0;
    std::int32_t rel = 0;
    if (!Read(call, &op, 1) || op != 0xE8 || !Read(call + 1, &rel, 4)) return 0;
    return FollowJumps(call + 5 + static_cast<std::uintptr_t>(rel));
}

std::uint32_t CategoryCount(std::uintptr_t list) {
    return (Get32(list + 4) - Get32(list)) / g_category_size;
}

// category type of a list index, 0xFF when it has no entry
std::uint8_t TypeOf(std::uintptr_t list, std::uint32_t index) {
    std::uint8_t out = 0xFF;
    g_type_of(reinterpret_cast<void*>(list), &out, index);
    return out;
}

// Appends a random tile to one category: an entry like the one of the game's
// random category (type 0, placeholder music), shown whatever the category's
// own type.
bool AddTile(std::uintptr_t list, std::uint32_t index) {
    if (!br::sites::WantsTile(g_categories, TypeOf(list, index))) return false;
    // the game's add refuses an entry whose difficulty is not one of its own:
    // a second try with the first difficulty
    int added = -1;
    for (int attempt = 0; attempt < 2 && added < 0; ++attempt) {
        std::memset(g_entry, 0, sizeof(g_entry));
        std::uint8_t a = 0, b = 0, entry_type = br::sites::kRandomType;
        g_entry_ctor(g_entry);
        const int music = g_dummy_music(reinterpret_cast<void*>(list));
        g_entry_init(g_entry, music, &a, &b, &entry_type, index);
        g_entry_flag(g_entry, 1);
        g_entry[g_hidden.always_off] = 1;
        if (attempt == 0 && g_tile_difficulty >= 0) {
            g_entry[g_follow.difficulty_off] = static_cast<std::uint8_t>(g_tile_difficulty);
        }
        added = g_category_add(reinterpret_cast<void*>(Get32(list) + index * g_category_size), g_entry, 0);
        g_entry_dtor(g_entry);
        if (added < 0 && attempt == 0 && !g_refused_logged) {
            g_refused_logged = true;
            Log("tile_difficulty=%d is refused by the game: tiles made with the first difficulty", g_tile_difficulty);
        }
    }
    return added >= 0;
}

void OnListStart(RegisterContext& ctx, void*) {
    g_building = ctx.edi;
}

// The whole list was rebuilt (edi = list): one tile at the end of every category.
void OnListEnd(RegisterContext& ctx, void*) {
    const std::uintptr_t list = ctx.edi;
    g_building = 0;
    int added = 0;
    for (std::uint32_t i = 0, n = CategoryCount(list); i < n; ++i) {
        if (AddTile(list, i)) ++added;
    }
    if (g_trace) Log("list built: %d random tile(s) added", added);
}

// The LEVEL category was rebuilt on its own: it lost its tile.
void OnLevelBuilt(RegisterContext& ctx, void*) {
    const std::uintptr_t list = g_builder.list_local ? Get32(ctx.ebp + g_builder.list_local) : ctx.ebx;
    if (list == g_building) return;  // part of a full rebuild: done at its end
    const std::uint32_t index = Get32(ctx.ebp + g_builder.index_arg);
    if (index >= CategoryCount(list)) return;
    AddTile(list, index);
}

// The game sorts a category's entries (cdecl sortEntries(begin, end, &compare),
// at its entry): our tile is the last entry and stays out of the sort.
void OnSort(RegisterContext& ctx, void*) {
    std::uint32_t range[2] = {};
    if (!Read(ctx.esp + 4, range, sizeof(range)) || range[1] < range[0] + g_entry_size) return;
    std::uint8_t type = 0xFF, always = 0;
    const std::uintptr_t last = range[1] - g_entry_size;
    if (!Read(last + g_follow.type_off, &type, 1) || !Read(last + g_hidden.always_off, &always, 1)) return;
    const std::uint32_t end = br::sites::SortEnd(range[0], range[1], g_entry_size, type, always);
    if (end != range[1]) {
        g_api->write_memory(reinterpret_cast<void*>(ctx.esp + br::sites::kSortEndArg),
                            reinterpret_cast<const std::uint8_t*>(&end), 4);
    }
}

// One of the game's difficulty setters is called (ecx = entry, [esp+4] = the
// wanted difficulty): on our tile, in the list or in the screen's copies of
// it, the game is handed a value its own check refuses.
void OnSetDifficulty(RegisterContext& ctx, void*) {
    static const std::uint8_t refused = br::sites::kNoDifficulty;
    std::uint8_t type = 0xFF, always = 0;
    if (!Read(ctx.ecx + g_follow.type_off, &type, 1) || !Read(ctx.ecx + g_hidden.always_off, &always, 1)) return;
    if (type != br::sites::kRandomType || always != 1) return;
    const std::uint32_t pointer = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&refused));
    g_api->write_memory(reinterpret_cast<void*>(ctx.esp + br::sites::kSetDifficultyArg),
                        reinterpret_cast<const std::uint8_t*>(&pointer), 4);
}

// Puts back the type of a tile copy that was shown to the game as a LEVEL entry.
void GiveBackType() {
    if (!g_borrowed_type) return;
    std::uint8_t type = 0xFF, always = 0;
    if (Read(g_borrowed_type + g_follow.type_off, &type, 1) && Read(g_borrowed_type + g_hidden.always_off, &always, 1) &&
        type == br::sites::kLevelType && always == 1) {
        const std::uint8_t random = br::sites::kRandomType;
        g_api->write_memory(reinterpret_cast<void*>(g_borrowed_type + g_follow.type_off), &random, 1);
    }
    g_borrowed_type = 0;
}

// The level / difficulty buttons, before the game looks at the cursor
// entry's type (ebx = the screen, ebp = cursor entry). On a tile of a LEVEL
// category the buttons must do what they do on its songs: move the level.
// The cursor entry is a copy; the game reloads it from the category when the
// level changes, else its type is put back the next time the mod runs.
void OnButtons(RegisterContext& ctx, void*) {
    GiveBackType();
    const std::uintptr_t cursor = ctx.ebp;
    std::uint8_t type = 0xFF, always = 0;
    if (!Read(cursor + g_follow.type_off, &type, 1) || !Read(cursor + g_hidden.always_off, &always, 1)) return;
    if (type != br::sites::kRandomType || always != 1) return;
    const std::uintptr_t list = ctx.ebx + g_screen.list_off;
    const std::uint32_t current = Get32(ctx.ebx + g_screen.current_off);
    if (current >= CategoryCount(list) || TypeOf(list, current) != br::sites::kLevelType) return;
    const std::uint8_t level = br::sites::kLevelType;
    if (g_api->write_memory(reinterpret_cast<void*>(cursor + g_follow.type_off), &level, 1)) g_borrowed_type = cursor;
}

// A tile's frame is being set (esi = the tile's data, bl = pattern of the
// frame cast, one per difficulty): our tiles take the pattern added to the
// layout for them, once the game has loaded the patched files.
void OnFrame(RegisterContext& ctx, void* site) {
    const int pattern = br::skin::Pattern();
    if (pattern < 0) return;
    std::uint8_t type = 0xFF, always = 0;
    if (!Read(ctx.esi + g_follow.type_off, &type, 1) || !Read(ctx.esi + g_hidden.always_off, &always, 1)) return;
    if (type == br::sites::kRandomType && always == 1) {
        ctx.ebx = (ctx.ebx & 0xFFFFFF00u) | static_cast<std::uint32_t>(pattern & 0xFF);
        static void* logged[8] = {};
        for (void*& slot : logged) {  // once per drawing function, to know which ones show our tiles
            if (slot == site) break;
            if (!slot) {
                slot = site;
                if (g_trace) Log("tile frame: pattern %d set by the drawing code at %08X", pattern, static_cast<int>(reinterpret_cast<std::uintptr_t>(site)));
                break;
            }
        }
    }
}

std::uint32_t NextRandom() {
    if (!g_random) g_random = GetTickCount() | 1u;
    g_random ^= g_random << 13;
    g_random ^= g_random >> 17;
    g_random ^= g_random << 5;
    return g_random;
}

// A song was decided (esi = the screen), before the game looks at the cursor
// entry. On one of our tiles, a random song of the category on screen takes
// the cursor entry's place - the way the game does it after its own draw -
// and the game goes on as if that song had been decided.
void OnDecide(RegisterContext& ctx, void*) {
    GiveBackType();
    g_return_to = -1;
    const std::uintptr_t cursor = ctx.esi + g_cursor_off;
    std::uint8_t type = 0xFF;
    if (!Read(cursor + g_follow.type_off, &type, 1) || type != br::sites::kRandomType) return;
    const std::uintptr_t list = ctx.esi + g_screen.list_off;
    const std::uint32_t current = Get32(ctx.esi + g_screen.current_off);
    if (current >= CategoryCount(list)) return;
    const std::uint8_t category_type = TypeOf(list, current);
    if (!br::sites::WantsTile(g_categories, category_type)) return;  // the game's own random category: its own draw

    void* category = g_category_of(reinterpret_cast<void*>(list), current);
    static std::uint16_t candidates[4096];
    std::uint32_t count = 0;
    std::memset(g_entry, 0, sizeof(g_entry));
    g_entry_ctor(g_entry);
    for (int i = 0; i < 4096 && g_entry_at(category, i, 0, g_entry) == 1; ++i) {
        // the songs of the category: same type as the category itself (not our tile)
        if (g_entry[g_follow.type_off] == category_type) candidates[count++] = static_cast<std::uint16_t>(i);
    }
    if (count && g_entry_at(category, candidates[br::sites::PickIndex(NextRandom(), count)], 0, g_entry) == 1) {
        if (g_trace) Log("random tile in category %d: 1 of %d song(s)", static_cast<int>(current), static_cast<int>(count));
        g_entry_assign(reinterpret_cast<void*>(cursor), g_entry);
        g_entry_refresh(reinterpret_cast<void*>(cursor));
        g_return_to = static_cast<int>(current);
    } else if (g_trace) {
        Log("random tile in category %d: no song to draw", static_cast<int>(current));
    }
    g_entry_dtor(g_entry);
}

// The screen is back and the game has just looked for the last selection
// (list in esi, or from the screen in ebx): after one of our tiles, the cursor goes back on that tile
// instead of the song that was drawn.
void OnRestore(RegisterContext& ctx, void*) {
    if (g_return_to < 0) return;
    const std::uintptr_t list = g_restore.list_off ? ctx.ebx + g_restore.list_off : ctx.esi;
    const std::uint32_t index = static_cast<std::uint32_t>(g_return_to);
    if (index >= CategoryCount(list) || !br::sites::WantsTile(g_categories, TypeOf(list, index))) return;
    const std::uintptr_t category = Get32(list) + index * g_category_size;
    const std::uint32_t begin = Get32(category + g_entries.begin_off), end = Get32(category + g_entries.end_off);
    if (end < begin + g_entry_size) return;
    const std::uintptr_t last = end - g_entry_size;
    std::uint8_t type = 0xFF;
    if (!Read(last + g_follow.type_off, &type, 1) || type != br::sites::kRandomType) return;  // no tile there
    const std::uint32_t entry = (end - begin) / g_entry_size - 1;
    g_api->write_memory(reinterpret_cast<void*>(ctx.ebp + g_restore.category_local),
                        reinterpret_cast<const std::uint8_t*>(&index), 4);
    g_api->write_memory(reinterpret_cast<void*>(ctx.ebp + g_restore.entry_local),
                        reinterpret_cast<const std::uint8_t*>(&entry), 4);
    if (g_trace) Log("back on the random tile of category %d (entry %d)", g_return_to, static_cast<int>(entry));
}

template <std::size_t N> bool UniqueSite(const char* pattern, std::uint8_t (&code)[N], std::uintptr_t& site) {
    const std::uintptr_t rva = g_api->scan_pattern(kModName, pattern, 0);
    if (!rva || g_api->scan_pattern(kModName, pattern, rva + 1)) return false;
    site = g_api->get_module_base() + rva;
    return Read(site, code, N);
}

// Offset of the byte that marks our tiles, see kHiddenPattern / kSetBytePattern.
bool FindAlwaysOffset(std::uintptr_t set_placeholder) {
    using namespace br::sites;
    std::uint8_t hidden[kHiddenLength] = {}, set[kSetByteLength] = {};
    std::uintptr_t va = 0;
    if (UniqueSite(kHiddenPattern, hidden, va)) {
        return ParseHiddenFn(hidden, sizeof(hidden), g_hidden) && g_hidden.type_off == g_follow.type_off;
    }
    char next[32];
    g_hidden.type_off = g_follow.type_off;
    return Read(set_placeholder, set, sizeof(set)) && NextBytePattern(set, sizeof(set), next, g_hidden.always_off) &&
           g_api->scan_pattern(kModName, next, 0) != 0;
}

bool Install() {
    using namespace br::sites;
    const std::uintptr_t base = g_api->get_module_base();

    std::uint8_t builder[kBuilderLength] = {}, end[kBuilderEndLength] = {}, entry[kEntryLength] = {};
    std::uint8_t start[kListStartLength] = {}, list_end[kListEndLength] = {}, follow[kFollowLength] = {};
    std::uint8_t sort[kSortLength] = {}, entry_at_code[kEntryAtSpan] = {};
    std::uint8_t decide[kDecideLength] = {}, changed[kChangedLength] = {};
    std::uintptr_t builder_va = 0, entry_va = 0, start_va = 0, list_end_va = 0, follow_va = 0, decide_va = 0, changed_va = 0;
    std::uintptr_t sort_va = 0, restore_va = 0;
    std::uint8_t restore[kRestoreEbxLength] = {};

    if (!(UniqueSite(kBuilderPattern, builder, builder_va) || UniqueSite(kBuilderSavedPattern, builder, builder_va)) ||
        !ParseBuilder(builder, sizeof(builder), g_builder) || !UniqueSite(kEntryPattern, entry, entry_va) ||
        entry_va < builder_va || entry_va - builder_va >= kBuilderSpan) {
        Log("LEVEL category builder not found on this build");
        return false;
    }
    // the builder's end: first match after its start, inside it
    const std::uintptr_t end_rva = g_api->scan_pattern(kModName, kBuilderEndPattern, builder_va - base);
    const std::uintptr_t end_va = base + end_rva;
    if (!end_rva || end_va - builder_va >= kBuilderSpan || !Read(end_va, end, sizeof(end)) ||
        !Match(end, sizeof(end), kBuilderEndPattern)) {
        Log("LEVEL category builder has an unexpected shape");
        return false;
    }
    if (!UniqueSite(kListStartPattern, start, start_va) || !UniqueSite(kListEndPattern, list_end, list_end_va) ||
        list_end_va < start_va || !(g_category_size = CategorySize(start, sizeof(start))) ||
        !UniqueSite(kDecidePattern, decide, decide_va) || !ParseDecideSite(decide, sizeof(decide), g_decide) ||
        !UniqueSite(kFollowPattern, follow, follow_va) || !ParseFollowSite(follow, sizeof(follow), g_follow) ||
        follow_va < decide_va || follow_va - decide_va > 0x200 ||
        !(UniqueSite(kChangedPattern, changed, changed_va) || UniqueSite(kChangedTwoArgsPattern, changed, changed_va)) || !ParseChangedSite(changed, sizeof(changed), g_screen) ||
        g_follow.list_off != g_screen.list_off ||
        g_decide.type_off != g_decide.entry_off + g_follow.type_off) {
        Log("category list / decide code not found on this build");
        return false;
    }
    g_cursor_off = g_decide.entry_off;

    const std::uintptr_t type_of = CallTarget(changed_va + kChangedTypeCall);
    const std::uintptr_t category_of = CallTarget(follow_va + kFollowCategoryCall);
    const std::uintptr_t entry_at = CallTarget(follow_va + kFollowEntryAtCall);
    const std::uintptr_t assign = CallTarget(follow_va + kFollowAssignCall);
    const std::uintptr_t refresh = CallTarget(follow_va + kFollowRefreshCall);
    const std::uintptr_t ctor = CallTarget(entry_va + kEntryCtorCall), dummy = CallTarget(entry_va + kEntryDummyCall);
    const std::uintptr_t init = CallTarget(entry_va + kEntryInitCall), flag = CallTarget(entry_va + kEntryFlagCall);
    const std::uintptr_t add = CallTarget(entry_va + kEntryAddCall), dtor = CallTarget(entry_va + kEntryDtorCall);
    const std::uintptr_t sort_fn =
        UniqueSite(kSortPattern, sort, sort_va) && ParseSortSite(sort, sizeof(sort), g_entries) ? CallTarget(sort_va + kSortCall) : 0;
    g_entry_size = Read(entry_at, entry_at_code, sizeof(entry_at_code)) ? FindEntrySize(entry_at_code, sizeof(entry_at_code)) : 0;
    if (!type_of || !ctor || !dummy || !init || !flag || !add || !dtor || !category_of || !entry_at || !assign || !refresh ||
        !sort_fn || !FindAlwaysOffset(flag) || !g_entry_size || g_entry_size > sizeof(g_entry)) {
        Log("entry functions not found");
        return false;
    }
    g_type_of = reinterpret_cast<TypeOfFn>(type_of);
    g_category_of = reinterpret_cast<CategoryOfFn>(category_of);
    g_entry_at = reinterpret_cast<EntryAtFn>(entry_at);
    g_entry_assign = reinterpret_cast<EntryAssignFn>(assign);
    g_entry_refresh = reinterpret_cast<EntryFn>(refresh);
    g_entry_ctor = reinterpret_cast<EntryFn>(ctor);
    g_entry_dtor = reinterpret_cast<EntryFn>(dtor);
    g_dummy_music = reinterpret_cast<DummyMusicFn>(dummy);
    g_entry_init = reinterpret_cast<EntryInitFn>(init);
    g_entry_flag = reinterpret_cast<EntryFlagFn>(flag);
    g_category_add = reinterpret_cast<CategoryAddFn>(add);

    if (!g_api->install_mid_hook(kModName, sort_fn - base, &OnSort, nullptr) ||
        !g_api->install_mid_hook(kModName, decide_va + kDecideHook - base, &OnDecide, nullptr) ||
        !g_api->install_mid_hook(kModName, end_va + kBuilderEndHook - base, &OnLevelBuilt, nullptr) ||
        !g_api->install_mid_hook(kModName, start_va + kListStartHook - base, &OnListStart, nullptr) ||
        !g_api->install_mid_hook(kModName, list_end_va + kListEndHook - base, &OnListEnd, nullptr)) {
        Log("hooks failed");
        return false;
    }

    // level buttons on a tile of a LEVEL category: optional
    std::uint8_t buttons[kButtonsLength] = {};
    std::uintptr_t buttons_va = 0;
    std::uint32_t buttons_type = 0;
    if (!UniqueSite(kButtonsPattern, buttons, buttons_va) || !ParseButtonsSite(buttons, sizeof(buttons), buttons_type) ||
        buttons_type != g_follow.type_off ||
        !g_api->install_mid_hook(kModName, buttons_va + kButtonsHook - base, &OnButtons, nullptr)) {
        Log("level buttons code not found: on a tile they change the difficulty");
    }

    // our own tile frame: optional
    std::uint8_t frame[kFrameLength] = {};
    if (!g_custom_tile) {
        Log("tile frame: the look of tile_difficulty (config)");
    } else {
        // the same inlined code sits in every tile drawing function: all of them
        std::uintptr_t from = 0;
        int hooked = 0;
        for (int i = 0; i < 8; ++i) {
            const std::uintptr_t rva = g_api->scan_pattern(kModName, kFramePattern, from);
            if (!rva) break;
            from = rva + 1;
            if (Read(base + rva, frame, sizeof(frame)) && Match(frame, sizeof(frame), kFramePattern) &&
                g_api->install_mid_hook(kModName, rva + kFrameHook, &OnFrame, reinterpret_cast<void*>(base + rva))) {
                ++hooked;
            }
        }
        if (hooked) {
            br::skin::Install(g_api);
        } else {
            Log("tile frame code not found: the tiles keep the look of tile_difficulty");
        }
    }

    // locked difficulty: optional
    if (g_lock_difficulty) {
        std::uintptr_t from = 0;
        std::size_t hooked = 0;
        for (; hooked <= kMaxSetDifficulty; ++hooked) {
            const std::uintptr_t rva = g_api->scan_pattern(kModName, kSetDifficultyPattern, from);
            if (!rva) break;
            from = rva + 1;
            if (hooked < kMaxSetDifficulty) g_api->install_mid_hook(kModName, rva, &OnSetDifficulty, nullptr);
        }
        if (hooked == 0 || hooked > kMaxSetDifficulty) {
            Log("difficulty setters: %d found - the tile's difficulty may follow the buttons", static_cast<int>(hooked));
        }
    }

    // back on the tile: optional, the rest works without it
    if (!(UniqueSite(kRestorePattern, restore, restore_va) || UniqueSite(kRestoreEbxPattern, restore, restore_va)) ||
        !ParseRestoreSite(restore, sizeof(restore), g_restore) ||
        !g_api->install_mid_hook(kModName, restore_va + g_restore.hook - base, &OnRestore, nullptr)) {
        Log("cursor restore code not found: back returns to the drawn song");
    }
    return true;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD, void*) {
    return TRUE;
}

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    g_api = api;
    api->log(kModName, "loaded");
    const bool enabled = api->get_config_int(kModName, "enabled", 1) != 0;
    g_trace = api->get_config_int(kModName, "trace", 0) != 0;
    // Difficulty shown by the tiles: 0 = BASIC, 1 = ADVANCED, 2 = EXPERT, 3 = MASTER, 4 = ULTIMA, 5 = WORLD'S END.
    g_tile_difficulty = api->get_config_int(kModName, "tile_difficulty", 5);
    g_lock_difficulty = api->get_config_int(kModName, "lock_tile_difficulty", 1) != 0;
    g_custom_tile = api->get_config_int(kModName, "custom_tile", 1) != 0;
    // Category types that get a tile: 4 song folders, 7 LEVEL, 8 WORLD'S END, 12 ULTIMA.
    char categories[64] = {};
    api->get_config_string(kModName, "categories", br::sites::kDefaultCategories, categories, sizeof(categories));
    categories[sizeof(categories) - 1] = 0;
    g_categories = br::sites::ParseTypeList(categories);
    if (!enabled) {
        api->log(kModName, "off in the config");
        return;
    }
    api->log(kModName, Install() ? "random tile at the end of every category"
                                 : "left as is on this build - see above");
}
