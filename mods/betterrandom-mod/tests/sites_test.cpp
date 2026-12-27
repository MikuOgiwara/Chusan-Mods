#include "sites.h"
#include "real_bytes.h"

#include <cstdio>
#include <vector>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

template <std::size_t N> static std::vector<std::uint8_t> Copy(const std::uint8_t (&a)[N]) {
    return std::vector<std::uint8_t>(a, a + N);
}

int main() {
    using namespace br::sites;

    // every site on both builds
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* builder = v ? kBuilder247 : kBuilder250;
        const std::uint8_t* end = v ? kBuilderEnd247 : kBuilderEnd250;
        const std::uint8_t* entry = v ? kEntry247 : kEntry250;
        const std::uint8_t* start = v ? kListStart247 : kListStart250;
        const std::uint8_t* list_end = v ? kListEnd247 : kListEnd250;
        const std::uint8_t* follow = v ? kFollow247 : kFollow250;
        const std::uint8_t* hidden = v ? kHidden247 : kHidden250;
        const std::uint8_t* decide = v ? kDecide247 : kDecide250;
        const std::uint8_t* changed = v ? kChanged247 : kChanged250;

        BuilderSite b;
        CHECK(ParseBuilder(builder, kBuilderLength, b));
        CHECK(b.index_arg == 0x140 && b.list_local == 0);
        CHECK(CategorySize(start, kListStartLength) == 0x2C);

        CHECK(Match(end, kBuilderEndLength, kBuilderEndPattern));
        CHECK(end[kBuilderEndHook] == 0x64 && end[kBuilderEndHook + 7] == 0x59);  // mov fs:[0],ecx; pop ecx

        CHECK(Match(entry, kEntryLength, kEntryPattern));
        for (std::size_t call : {kEntryCtorCall, kEntryDummyCall, kEntryInitCall, kEntryFlagCall, kEntryAddCall,
                                 kEntryDtorCall}) {
            CHECK(entry[call] == 0xE8);
        }

        CHECK(Match(start, kListStartLength, kListStartPattern));
        CHECK(start[kListStartHook] == 0x8B && start[kListStartHook + 5] == 0x8B);  // 5 bytes, no relative operand
        CHECK(Match(list_end, kListEndLength, kListEndPattern));
        CHECK(list_end[kListEndHook] == 0x8B && list_end[kListEndHook + 3] == 0xC6);

        DecideSite d;
        CHECK(ParseDecideSite(decide, kDecideLength, d));
        CHECK(decide[kDecideHook] == 0x80);
        ChangedSite c;
        CHECK(ParseChangedSite(changed, kChangedLength, c));
        // the screen's layout differs between the two builds
        CHECK(c.current_off == (v ? 0xB3Cu : 0xB14u) && c.list_off == (v ? 0xB64u : 0xB3Cu));
        CHECK(d.type_off == (v ? 0x592u : 0x56Au) && d.entry_off == (v ? 0x58Cu : 0x564u));
        CHECK(changed[kChangedTypeCall] == 0xE8);

        FollowSite f;
        CHECK(ParseFollowSite(follow, kFollowLength, f));
        CHECK(f.difficulty_off == 4);
        const std::uint8_t* frame = v ? kFrame247 : kFrame250;
        CHECK(Match(frame, kFrameLength, kFramePattern));
        CHECK(frame[kFrameHook] == 0x8B && frame[kFrameHook + 1] == 0x8E && frame[kFrameHook + 6] == 0x6A);  // 6 bytes, no relative operand
        std::uint32_t buttons_type = 0;
        CHECK(ParseButtonsSite(v ? kButtons247 : kButtons250, kButtonsLength, buttons_type));
        CHECK(buttons_type == f.type_off);
        CHECK((v ? kButtons247 : kButtons250)[kButtonsHook] == 0x80 && (v ? kButtons247 : kButtons250)[kButtonsHook + 4] == 0x56);
        for (const std::uint8_t* setter : {v ? kSetDifficulty247_0 : kSetDifficulty250_0, v ? kSetDifficulty247_1 : kSetDifficulty250_1}) {
            CHECK(Match(setter, kSetDifficultyLength, kSetDifficultyPattern));
            CHECK(setter[4] == 0xF1 && setter[5] == 0xE8);          // hook = the 5 bytes before the first call
            CHECK(setter[13] == 0x10);                               // the pointer: [esp+4] at the entry, +0xC after 3 pushes
        }
        CHECK(f.type_off == 6 && f.list_off == c.list_off && d.type_off == d.entry_off + f.type_off);
        for (std::size_t call : {kFollowCategoryCall, kFollowEntryAtCall, kFollowAssignCall, kFollowRefreshCall}) {
            CHECK(follow[call] == 0xE8);
        }
        const std::uint8_t* sort = v ? kSort247 : kSort250;
        const std::uint8_t* entry_at = v ? kEntryAt247 : kEntryAt250;
        SortSite ss;
        CHECK(ParseSortSite(sort, kSortLength, ss) && sort[kSortCall] == 0xE8);
        CHECK(ss.end_off == 0x24 && ss.begin_off == 0x20);  // end pushed first, then begin: cdecl (begin, end, &compare)
        const std::uint8_t* restore = v ? kRestore247 : kRestore250;
        RestoreSite rs;
        CHECK(ParseRestoreSite(restore, kRestoreLength, rs));
        CHECK(rs.category_local == -0x1C && rs.entry_local == -0x14 && restore[kRestoreHook] == 0x8A);
        CHECK(FindEntrySize(entry_at, kEntryAtSpan) == 0x11C);
        CHECK(FindEntrySize(entry_at, 40) == 0);

        HiddenFn h;
        CHECK(ParseHiddenFn(hidden, kHiddenLength, h));
        CHECK(h.type_off == f.type_off && h.always_off == 0x7D);
    }

    // shapes that must be refused
    {
        DecideSite d;
        auto e = Copy(kDecide250);
        e[16] = 0x00; e[17] = 0x01;                      // the type is not a field of the cursor entry
        CHECK(!ParseDecideSite(e.data(), e.size(), d));
        CHECK(!ParseDecideSite(kDecide250, 10, d));
        HiddenFn h;
        auto x = Copy(kHidden250);
        x[11] = x[2];                                    // "always shown" flag on the type byte itself
        CHECK(!ParseHiddenFn(x.data(), x.size(), h));
        FollowSite f;
        CHECK(!ParseFollowSite(kFollow250, 40, f));
        std::uint32_t buttons_type = 0;
        auto bt = Copy(kButtons250);
        bt[11] = 4;                                      // tests another type than the LEVEL one
        CHECK(!ParseButtonsSite(bt.data(), bt.size(), buttons_type));
        RestoreSite rs;
        auto r = Copy(kRestore250);
        r[8] = r[2];                                     // both results in the same local
        CHECK(!ParseRestoreSite(r.data(), r.size(), rs));
    }

    // a sort stops before our tile (last entry, type 0, always shown), and only then
    CHECK(SortEnd(0x1000, 0x1000 + 5 * 0x11C, 0x11C, kRandomType, 1) == 0x1000 + 4 * 0x11C);
    CHECK(SortEnd(0x1000, 0x1000 + 5 * 0x11C, 0x11C, kGenreType, 0) == 0x1000 + 5 * 0x11C);
    CHECK(SortEnd(0x1000, 0x1000 + 5 * 0x11C, 0x11C, kRandomType, 0) == 0x1000 + 5 * 0x11C);  // the game's own random entry
    CHECK(SortEnd(0x1000, 0x1000, 0x11C, kRandomType, 1) == 0x1000);                          // empty range
    CHECK(SortEnd(0x1000, 0x1000 + 0x11C, 0x11C, kRandomType, 1) == 0x1000);

    // which categories get a tile, and the draw among the candidates
    {
        const TypeSet d = ParseTypeList(kDefaultCategories);
        CHECK(WantsTile(d, kGenreType) && WantsTile(d, kLevelType) && WantsTile(d, 8) && WantsTile(d, 12));
        CHECK(!WantsTile(d, kRandomType) && !WantsTile(d, 1) && !WantsTile(d, 5) && !WantsTile(d, 0xFF));
        const TypeSet c = ParseTypeList(" 7 ; 0, 255,300,x12 ,99999999999");
        CHECK(WantsTile(c, 7) && WantsTile(c, 12) && !WantsTile(c, 4));
        CHECK(!WantsTile(c, 0) && !WantsTile(c, 0xFF) && !WantsTile(c, 44));   // 0 and 255 never, 300 out of range
        const TypeSet none = ParseTypeList("");
        CHECK(!WantsTile(none, 4) && !WantsTile(none, 7));
    }
    CHECK(PickIndex(0, 5) == 0 && PickIndex(7, 5) == 2 && PickIndex(0xFFFFFFFF, 94) < 94);
    CHECK(PickIndex(123, 0) == 0 && PickIndex(123, 1) == 0);

    // 2.55: other registers, bigger categories, no "hidden" test
    {
        BuilderSite b;
        CHECK(ParseBuilder(kBuilder255, sizeof(kBuilder255), b) && b.index_arg == 0x15C && b.list_local == -0x48);
        CHECK(Match(kBuilderEnd255, sizeof(kBuilderEnd255), kBuilderEndPattern));
        CHECK(Match(kEntry255, sizeof(kEntry255), kEntryPattern));
        CHECK(CategorySize(kListStart255, sizeof(kListStart255)) == 0x3C);
        ChangedSite c;
        CHECK(ParseChangedSite(kChanged255, sizeof(kChanged255), c) && c.current_off == 0xC10 && c.list_off == 0xC38);
        CHECK(kChanged255[c.rebuild_call] == 0xE8);
        RestoreSite r;
        CHECK(ParseRestoreSite(kRestore255, sizeof(kRestore255), r));
        CHECK(r.entry_local == -0x18 && r.category_local == -0x20 && r.list_off == 0xC38 && kRestore255[r.hook] == 0x8A);
        char next[32];
        std::uint32_t off = 0;
        CHECK(NextBytePattern(kSetByte255, sizeof(kSetByte255), next, off) && off == 0x7D);
        CHECK(std::strcmp(next, "8A 44 24 04 88 41 7D C2 04 00") == 0);
    }

    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
