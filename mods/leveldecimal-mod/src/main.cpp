#include "sites.h"

#include <chusan/modapi.h>

#include <windows.h>

#include <cstdint>
#include <cstdio>

namespace {

constexpr const char* kModName = "leveldecimal_mod";

using BuildFn = void(__thiscall*)(void* list, std::uint32_t index);
using OptionsFn = std::uintptr_t(__thiscall*)(void* holder_value);
using ChangedFn = void(__thiscall*)(void* screen);
using TextFn = const char*(__thiscall*)(std::uint32_t* index);

const ModAPI* g_api = nullptr;
bool g_trace = false;
bool g_name = true;  // the decimal in the category name

// derived from the game's code at load
BuildFn g_build = nullptr;
OptionsFn g_options_of = nullptr;
std::uintptr_t g_options_holder = 0;
std::uint32_t g_index_off = 0;
ld::sites::Getter g_min, g_max, g_text;
TextFn g_text_of = nullptr;  // null = names left as they are
ld::sites::ChangedSite g_changed;
ChangedFn g_level_changed = nullptr;  // the game's "level filter changed" (rebuild + refresh)
ld::sites::ButtonsSite g_buttons;
ld::sites::CanMoveSite g_can_move;
ld::sites::RestoreSite g_restore;
ld::sites::EntriesSite g_entries;
std::uint32_t g_entry_size = 0, g_difficulty_off = 0;
bool g_from_ours = false;  // the song being played was decided on our category
std::uintptr_t g_next_return = 0;  // return address of `call buildNext` in the list builder

// state
std::uintptr_t g_list = 0;   // list holding our category
int g_decimal = -1;          // its index in that list
int g_tenths = 0;            // constant x10 shown by it (143 = 14.3)
std::uint32_t g_last_index = 0;
bool g_empty = false;
bool g_busy = false;
bool g_swallow = false;        // the game's own level step for this press must be undone
std::uint32_t g_swallow_index = 0;

void Log(const char* fmt, int a = 0, int b = 0, int c = 0) {
    char msg[200];
    std::snprintf(msg, sizeof(msg), fmt, a, b, c);
    g_api->log(kModName, msg);
}

bool Read(std::uintptr_t va, void* out, std::size_t n) {
    return g_api->read_memory(reinterpret_cast<const void*>(va), out, static_cast<std::uint32_t>(n));
}

std::uint32_t g_category_size = 0;

bool Write32(std::uintptr_t va, std::uint32_t v) {
    return g_api->write_memory(reinterpret_cast<void*>(va), reinterpret_cast<const std::uint8_t*>(&v), 4);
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

// address of the selected level filter index, 0 when the options are not there
std::uintptr_t IndexAddress() {
    const std::uint32_t holder = Get32(g_options_holder);
    if (!holder) return 0;
    const std::uintptr_t options = g_options_of(reinterpret_cast<void*>(holder));
    return options ? options + g_index_off : 0;
}

std::uint32_t RecordCount() {
    const std::uint32_t table = Get32(g_min.table);
    if (!table) return 0;
    return (Get32(table + g_min.end_off) - Get32(table + g_min.begin_off)) / ld::sites::kRecordSize;
}

std::uintptr_t Record(std::uint32_t index) {
    const std::uint32_t table = Get32(g_min.table);
    if (!table || index >= RecordCount()) return 0;
    return Get32(table + g_min.begin_off) + index * ld::sites::kRecordSize;
}

// lowest and highest level (x100) of the table, and the filter of a whole level
void Bounds(std::uint32_t& lowest, std::uint32_t& highest) {
    lowest = 0xFFFFFFFF;
    highest = 0;
    for (std::uint32_t i = 0, n = RecordCount(); i < n; ++i) {
        const std::uintptr_t r = Record(i);
        const std::uint32_t lo = Get32(r + g_min.field_off), hi = Get32(r + g_max.field_off);
        if (!hi) continue;
        if (lo < lowest) lowest = lo;
        if (hi > highest) highest = hi;
    }
}

int FilterOf(int tenths) {
    std::uint32_t mins[64] = {}, maxs[64] = {};
    std::uint32_t n = RecordCount();
    if (n > 64) n = 64;
    for (std::uint32_t i = 0; i < n; ++i) {
        const std::uintptr_t r = Record(i);
        mins[i] = Get32(r + g_min.field_off);
        maxs[i] = Get32(r + g_max.field_off);
    }
    return ld::sites::FilterFor(mins, maxs, n, tenths);
}

// Builds our category for one decimal with the game's own LEVEL builder: the
// selected filter's range is narrowed for the time of the call. False = the
// category came out empty.
bool BuildAt(std::uintptr_t list, int index, int tenths) {
    const std::uintptr_t index_address = IndexAddress();
    std::uint32_t filter = index_address ? Get32(index_address) : 0;
    const std::uintptr_t record = index_address ? Record(filter) : 0;
    if (!record) return false;
    const std::uint32_t old_min = Get32(record + g_min.field_off), old_max = Get32(record + g_max.field_off);
    const std::uint32_t old_text = g_text_of ? Get32(record + g_text.field_off) : 0;
    static char name[64];
    if (g_text_of) {
        // the text field is an offset into a string pool: point it at our name
        const char* game_name = g_text_of(&filter);
        ld::sites::DecimalName(game_name, tenths, name, sizeof(name));
        const std::uint32_t pool = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(game_name)) - old_text;
        Write32(record + g_text.field_off, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(name)) - pool);
    }
    if (!Write32(record + g_min.field_off, ld::sites::DecimalMin(tenths)) ||
        !Write32(record + g_max.field_off, ld::sites::DecimalMax(tenths))) {
        Write32(record + g_min.field_off, old_min);
        if (g_text_of) Write32(record + g_text.field_off, old_text);
        return false;
    }
    g_empty = false;
    g_busy = true;
    g_build(reinterpret_cast<void*>(list), static_cast<std::uint32_t>(index));
    g_busy = false;
    Write32(record + g_min.field_off, old_min);
    Write32(record + g_max.field_off, old_max);
    if (g_text_of) Write32(record + g_text.field_off, old_text);
    return !g_empty;
}

// Follows the LEVEL category: same whole level, decimal kept when possible,
// else the first decimal of that level that has songs.
void SyncAndBuild(std::uintptr_t list, int index) {
    const std::uintptr_t index_address = IndexAddress();
    const std::uintptr_t record = index_address ? Record(Get32(index_address)) : 0;
    if (!record) return;
    const int wanted = ld::sites::SyncTenths(g_tenths, Get32(record + g_min.field_off));
    if (wanted == g_tenths) {
        BuildAt(list, index, g_tenths);
        return;
    }
    for (int t = wanted; t < wanted + 10; ++t) {
        if (BuildAt(list, index, t)) {
            g_tenths = t;
            if (g_trace) Log("follows LEVEL: now %d.%d", t / 10, t % 10);
            return;
        }
    }
    g_tenths = wanted;
    BuildAt(list, index, g_tenths);
}

// One decimal up or down from our category, empty decimals skipped. Returns
// the level filter that goes with the decimal now shown (14.3 -> LEVEL 14,
// 14.7 -> LEVEL 14+).
std::uint32_t Step(std::uintptr_t list, int index, int direction, std::uint32_t current_filter) {
    std::uint32_t lowest = 0, highest = 0;
    Bounds(lowest, highest);
    int t = g_tenths;
    bool found = false;
    for (int tries = 0; tries < 200; ++tries) {
        t += direction;
        if (t < 0 || ld::sites::DecimalMin(t) < lowest || ld::sites::DecimalMin(t) > highest) break;
        if (BuildAt(list, index, t)) {
            found = true;
            break;
        }
    }
    if (!found) {
        if (g_trace) Log("step %d: no other decimal with songs, stays on %d.%d", direction, g_tenths / 10, g_tenths % 10);
        BuildAt(list, index, g_tenths);
        return current_filter;
    }
    g_tenths = t;
    if (g_trace) Log("step %d: now %d.%d", direction, t / 10, t % 10);
    const int filter = FilterOf(t);
    return filter >= 0 ? static_cast<std::uint32_t>(filter) : current_filter;
}

// List builder, entry of the builder called right after the LEVEL one:
// ecx = list, ebx = its index. Ours takes that index, the rest moves by one.
void OnNextBuilder(RegisterContext& ctx, void*) {
    if (g_busy) return;
    std::uint32_t ret = 0, arg = 0;
    if (!Read(ctx.esp, &ret, 4) || ret != g_next_return || !Read(ctx.esp + 4, &arg, 4) || arg != ctx.ebx) return;
    const std::uintptr_t list = ctx.ecx;
    const int index = static_cast<int>(ctx.ebx);
    if (!Write32(ctx.esp + 4, arg + 1)) return;
    ctx.ebx = arg + 1;
    g_list = list;
    g_decimal = index;
    SyncAndBuild(list, index);
    if (const std::uintptr_t a = IndexAddress()) g_last_index = Get32(a);
    if (g_trace) Log("list built: decimal category at index %d (%d.%d)", index, g_tenths / 10, g_tenths % 10);
}

// A song was decided (esi = the screen): was the cursor on our category?
void OnDecide(RegisterContext& ctx, void*) {
    const std::uintptr_t self = ctx.esi;
    g_from_ours = g_decimal >= 0 && self + g_changed.list_off == g_list &&
                  Get32(self + g_changed.current_off) == static_cast<std::uint32_t>(g_decimal);
    if (g_trace) Log(g_from_ours ? "song decided on the decimal category" : "song decided on another category");
}

// Song select is back and the game has just looked for the last selection
// (list in esi, or from the screen in ebx): it found the song in its own LEVEL category, which comes
// before ours. After a song decided on our category, the cursor goes back to
// the same chart in ours.
void OnRestore(RegisterContext& ctx, void*) {
    if (!g_from_ours) return;
    g_from_ours = false;
    const std::uintptr_t list = g_restore.list_off ? ctx.ebx + g_restore.list_off : ctx.esi;
    if (list != g_list || g_decimal < 0) return;
    const std::uintptr_t categories = Get32(list);
    const std::uint32_t count = categories ? (Get32(list + 4) - categories) / g_category_size : 0;
    const std::uint32_t found = Get32(ctx.ebp + g_restore.category_local), entry = Get32(ctx.ebp + g_restore.entry_local);
    if (found >= count || static_cast<std::uint32_t>(g_decimal) >= count || found == static_cast<std::uint32_t>(g_decimal)) return;

    const std::uintptr_t from = categories + found * g_category_size;
    const std::uint32_t from_begin = Get32(from + g_entries.begin_off), from_end = Get32(from + g_entries.end_off);
    if (from_end < from_begin || entry >= (from_end - from_begin) / g_entry_size) return;
    const std::uintptr_t chart = from_begin + entry * g_entry_size;
    const std::uint32_t music = Get32(chart);
    std::uint8_t difficulty = 0;
    Read(chart + g_difficulty_off, &difficulty, 1);

    const std::uintptr_t ours = categories + static_cast<std::uint32_t>(g_decimal) * g_category_size;
    const std::uint32_t begin = Get32(ours + g_entries.begin_off), end = Get32(ours + g_entries.end_off);
    if (end < begin) return;
    const std::uint32_t entries = (end - begin) / g_entry_size;
    static std::uint8_t copy[0x400];
    int index = -1;
    for (std::uint32_t i = 0; i < entries && index < 0; ++i) {
        if (!Read(begin + i * g_entry_size, copy, g_entry_size)) break;
        if (ld::sites::FindChart(copy, 1, g_entry_size, g_difficulty_off, music, difficulty) == 0) index = static_cast<int>(i);
    }
    if (index < 0) {
        if (g_trace) Log("back: music %d not in the decimal category, cursor left on LEVEL", static_cast<int>(music));
        return;
    }
    Write32(ctx.ebp + g_restore.category_local, static_cast<std::uint32_t>(g_decimal));
    Write32(ctx.ebp + g_restore.entry_local, static_cast<std::uint32_t>(index));
    if (g_trace) Log("back on the decimal category (index %d), entry %d", g_decimal, index);
}

// The level buttons, at the entry of their handler (ecx = the screen,
// [esp+4] = &button). On our category the mod does the step itself, whatever
// the game would allow for its own LEVEL filter (it refuses to go past its
// last filter, which would stop the decimals there), then lets the game's
// "level changed" code rebuild and refresh.
void OnButtons(RegisterContext& ctx, void*) {
    g_swallow = false;
    if (g_busy) return;
    const std::uintptr_t self = ctx.ecx;
    if (self + g_changed.list_off != g_list || g_decimal < 0 ||
        Get32(self + g_changed.current_off) != static_cast<std::uint32_t>(g_decimal)) {
        return;
    }
    const std::uintptr_t index_address = IndexAddress();
    const std::uint32_t button_at = Get32(ctx.esp + ld::sites::kButtonsArg);
    std::uint32_t button = 0;
    if (!index_address || !button_at || !Read(button_at, &button, 4)) return;
    const std::uint32_t before = Get32(index_address);
    const std::uint32_t filter = Step(g_list, g_decimal, button == g_buttons.up ? 1 : -1, before);
    Write32(index_address, filter);
    g_last_index = filter;
    g_level_changed(reinterpret_cast<void*>(self));
    // if the game now moves its filter for the same press, that move is undone
    g_swallow = true;
    g_swallow_index = filter;
}

// The game is about to decide whether a level button is lit (esi or edi = the
// screen). It looks at the level filter in its working copy of the options:
// on our category both buttons work whatever that filter is, so the copy gets
// a filter in the middle of the table; elsewhere it gets the real one back.
void OnCanMove(RegisterContext& ctx, void*) {
    const std::uintptr_t self = g_can_move.screen_in_edi ? ctx.edi : ctx.esi;
    const std::uintptr_t index_address = IndexAddress();
    if (!index_address) return;
    const bool ours = self + g_changed.list_off == g_list && g_decimal >= 0 &&
                      Get32(self + g_changed.current_off) == static_cast<std::uint32_t>(g_decimal);
    const std::uint32_t value = ours ? ld::sites::MiddleFilter(RecordCount()) : Get32(index_address);
    const std::uintptr_t copy = self + g_can_move.options_off + g_index_off;
    if (Get32(copy) != value) Write32(copy, value);
}

// Song select, the game has just changed the level filter (ecx = the screen).
void OnLevelChanged(RegisterContext& ctx, void*) {
    if (g_busy) return;
    const std::uintptr_t index_address = IndexAddress();
    if (!index_address) return;
    if (g_swallow) {
        g_swallow = false;
        if (Get32(index_address) != g_swallow_index) Write32(index_address, g_swallow_index);
    }
    g_last_index = Get32(index_address);
}

// The game rebuilds the LEVEL category (ecx = list): ours follows.
void OnRebuildLevel(RegisterContext& ctx, void*) {
    if (g_busy || ctx.ecx != g_list || g_decimal < 0) return;
    SyncAndBuild(g_list, g_decimal);
    if (const std::uintptr_t a = IndexAddress()) g_last_index = Get32(a);
}

void OnEmptyCategory(RegisterContext&, void*) {
    g_empty = true;
}

template <std::size_t N> bool UniqueSite(const char* pattern, std::uint8_t (&code)[N], std::uintptr_t& site) {
    const std::uintptr_t rva = g_api->scan_pattern(kModName, pattern, 0);
    if (!rva || g_api->scan_pattern(kModName, pattern, rva + 1)) return false;
    site = g_api->get_module_base() + rva;
    return Read(site, code, N);
}

bool Inside(std::uintptr_t site, std::uintptr_t builder) {
    return site > builder && site - builder < ld::sites::kBuilderSpan;
}

bool Install() {
    using namespace ld::sites;
    const std::uintptr_t base = g_api->get_module_base();

    const char* builder_pattern = kBuilderPattern;
    std::uintptr_t builder_rva = g_api->scan_pattern(kModName, builder_pattern, 0);
    if (!builder_rva) builder_rva = g_api->scan_pattern(kModName, builder_pattern = kBuilderSavedPattern, 0);
    if (!builder_rva || g_api->scan_pattern(kModName, builder_pattern, builder_rva + 1)) {
        Log("LEVEL category builder not found on this build");
        return false;
    }
    const std::uintptr_t builder = base + builder_rva;

    std::uint8_t option[kOptionLength] = {}, range[kRangeLength] = {}, empty[kEmptyLength] = {};
    std::uint8_t list[kListLength] = {}, changed[kChangedLength] = {}, getter[kGetterLength] = {};
    std::uintptr_t option_va = 0, range_va = 0, empty_va = 0, list_va = 0, changed_va = 0, buttons_va = 0;
    std::uint8_t buttons[kButtonsLength] = {};
    OptionSite o;
    if (!UniqueSite(kOptionPattern, option, option_va) || !Inside(option_va, builder) ||
        !ParseOptionSite(option, sizeof(option), o) ||
        !UniqueSite(kRangePattern, range, range_va) || !Inside(range_va, builder) ||
        !ParseRangeSite(range, sizeof(range)) ||
        !UniqueSite(kEmptyPattern, empty, empty_va) || !Inside(empty_va, builder)) {
        Log("LEVEL category builder has an unexpected shape");
        return false;
    }
    const std::uintptr_t max_fn = CallTarget(range_va + kRangeMaxCall), min_fn = CallTarget(range_va + kRangeMinCall);
    if (!min_fn || !max_fn || !Read(min_fn, getter, sizeof(getter)) || !ParseGetter(getter, sizeof(getter), g_min) ||
        !Read(max_fn, getter, sizeof(getter)) || !ParseGetter(getter, sizeof(getter), g_max) ||
        g_min.table != g_max.table || g_min.begin_off != g_max.begin_off || g_min.field_off == g_max.field_off) {
        Log("level filter table getters have an unexpected shape");
        return false;
    }
    const std::uintptr_t options_fn = CallTarget(option_va + o.options_call);
    if (!UniqueSite(kListPattern, list, list_va) || CallTarget(list_va + kListLevelCall) != builder ||
        !(UniqueSite(kChangedPattern, changed, changed_va) || UniqueSite(kChangedTwoArgsPattern, changed, changed_va)) ||
        !ParseChangedSite(changed, sizeof(changed), g_changed) ||
        !UniqueSite(kButtonsPattern, buttons, buttons_va) || !ParseButtonsSite(buttons, sizeof(buttons), g_buttons) ||
        !options_fn) {
        Log("category list code has an unexpected shape");
        return false;
    }
    const std::uintptr_t next_builder = CallTarget(list_va + kListNextCall);
    const std::uintptr_t rebuild = CallTarget(changed_va + g_changed.rebuild_call);
    if (!next_builder || !rebuild) return false;

    g_build = reinterpret_cast<BuildFn>(builder);
    g_options_of = reinterpret_cast<OptionsFn>(options_fn);
    g_options_holder = o.holder;
    g_index_off = o.index_off;
    g_next_return = list_va + kListNextReturn;
    g_level_changed = reinterpret_cast<ChangedFn>(changed_va);

    if (!g_api->install_mid_hook(kModName, empty_va + kEmptyHook - base, &OnEmptyCategory, nullptr) ||
        !g_api->install_mid_hook(kModName, rebuild - base, &OnRebuildLevel, nullptr) ||
        !g_api->install_mid_hook(kModName, changed_va - base, &OnLevelChanged, nullptr) ||
        !g_api->install_mid_hook(kModName, buttons_va - base, &OnButtons, nullptr) ||
        !g_api->install_mid_hook(kModName, next_builder - base, &OnNextBuilder, nullptr)) {
        Log("hooks failed");
        return false;
    }


    // name: optional, the category works without it
    std::uint8_t name[kNameLength] = {}, text_getter[kTextGetterLength] = {};
    std::uintptr_t name_va = 0;
    const std::uintptr_t text_fn = g_name && (UniqueSite(kNamePattern, name, name_va) || UniqueSite(kNameEdiPattern, name, name_va)) && Inside(name_va, builder)
                                       ? CallTarget(name_va + kNameTextCall) : 0;
    if (!g_name) {
        Log("category name: left as is (config)");
    } else if (!text_fn || !Read(text_fn, text_getter, sizeof(text_getter)) ||
               !ParseTextGetter(text_getter, sizeof(text_getter), g_text) || g_text.table != g_min.table ||
               g_text.begin_off != g_min.begin_off) {
        Log("category name: code not found on this build, the decimal is not shown");
    } else {
        g_text_of = reinterpret_cast<TextFn>(text_fn);
    }

    // lit buttons on our category: optional
    std::uint8_t can_move[kCanMoveLength] = {};
    std::uintptr_t can_move_va = 0;
    if (!(UniqueSite(kCanMovePattern, can_move, can_move_va) || UniqueSite(kCanMoveEdiPattern, can_move, can_move_va)) ||
        !ParseCanMoveSite(can_move, sizeof(can_move), g_can_move) ||
        !g_api->install_mid_hook(kModName, can_move_va - base, &OnCanMove, nullptr)) {
        Log("level buttons state code not found: a button may look off on the decimal category and still work");
    }

    // back on our category after a song: optional
    std::uint8_t decide[kDecideLength] = {}, restore[kRestoreEbxLength] = {}, size[kCategorySizeLength] = {}, sort[kSortLength] = {};
    std::uint8_t follow[kFollowLength] = {}, entry_at_code[kEntryAtSpan] = {};
    std::uintptr_t decide_va = 0, restore_va = 0, sort_va = 0, follow_va = 0, size_va = 0;
    const bool back =
        UniqueSite(kCategorySizePattern, size, size_va) && (g_category_size = CategorySize(size, sizeof(size))) != 0 &&
        UniqueSite(kDecidePattern, decide, decide_va) &&
        (UniqueSite(kRestorePattern, restore, restore_va) || UniqueSite(kRestoreEbxPattern, restore, restore_va)) &&
        ParseRestoreSite(restore, sizeof(restore), g_restore) && UniqueSite(kSortPattern, sort, sort_va) &&
        ParseSortSite(sort, sizeof(sort), g_entries) && UniqueSite(kFollowPattern, follow, follow_va) &&
        ParseFollowSite(follow, sizeof(follow), g_difficulty_off);
    const std::uintptr_t entry_at = back ? CallTarget(follow_va + kFollowEntryAtCall) : 0;
    g_entry_size = entry_at && Read(entry_at, entry_at_code, sizeof(entry_at_code))
                       ? FindEntrySize(entry_at_code, sizeof(entry_at_code)) : 0;
    if (!g_entry_size || !g_api->install_mid_hook(kModName, decide_va + kDecideHook - base, &OnDecide, nullptr) ||
        !g_api->install_mid_hook(kModName, restore_va + g_restore.hook - base, &OnRestore, nullptr)) {
        Log("cursor restore code not found: after a song the cursor comes back on the LEVEL category");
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
    g_name = api->get_config_int(kModName, "header", 1) != 0;
    if (!enabled) {
        api->log(kModName, "off in the config");
        return;
    }
    api->log(kModName, Install() ? "decimal LEVEL category on, right of the LEVEL category"
                                 : "left as is on this build - see above");
}
