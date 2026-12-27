#include "sites.h"
#include "real_bytes.h"

#include <cstdio>
#include <cstring>
#include <vector>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

template <std::size_t N> static std::vector<std::uint8_t> Copy(const std::uint8_t (&a)[N]) {
    return std::vector<std::uint8_t>(a, a + N);
}

int main() {
    using namespace ld::sites;

    // every site on both builds
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* option = v ? kOption247 : kOption250;
        const std::uint8_t* range = v ? kRange247 : kRange250;
        const std::uint8_t* min_getter = v ? kMinGetter247 : kMinGetter250;
        const std::uint8_t* max_getter = v ? kMaxGetter247 : kMaxGetter250;
        const std::uint8_t* empty = v ? kEmpty247 : kEmpty250;
        const std::uint8_t* list = v ? kList247 : kList250;
        const std::uint8_t* changed = v ? kChanged247 : kChanged250;

        OptionSite o;
        CHECK(ParseOptionSite(option, kOptionLength, o));
        CHECK(o.holder != 0 && o.index_off == 0x5C && option[o.options_call] == 0xE8);

        CHECK(ParseRangeSite(range, kRangeLength));
        CHECK(range[kRangeMaxCall] == 0xE8 && range[kRangeMinCall] == 0xE8);

        Getter lo, hi;
        CHECK(ParseGetter(min_getter, kGetterLength, lo));
        CHECK(ParseGetter(max_getter, kGetterLength, hi));
        CHECK(lo.table == hi.table && lo.begin_off == 0x1C && lo.end_off == 0x20);
        CHECK(lo.field_off == 0x14 && hi.field_off == 0x18);

        CHECK(Match(empty, kEmptyLength, kEmptyPattern));
        CHECK(empty[kEmptyHook] == 0xFF && empty[kEmptyHook + 3] == 0x8D);  // push [ebp+x]; lea eax,[ebp+y]

        CHECK(Match(list, kListLength, kListPattern));
        CHECK(list[kListLevelCall] == 0xE8 && list[kListNextCall] == 0xE8 && list[kListNextReturn] == 0x43);

        const std::uint8_t* name = v ? kName247 : kName250;
        const std::uint8_t* text_getter = v ? kTextGetter247 : kTextGetter250;
        CHECK(Match(name, kNameLength, kNamePattern) && name[kNameTextCall] == 0xE8);
        Getter text;
        CHECK(ParseTextGetter(text_getter, kTextGetterLength, text));
        CHECK(text.table == lo.table && text.begin_off == lo.begin_off && text.field_off == 0x0C);

        CanMoveSite cm;
        CHECK(ParseCanMoveSite(v ? kCanMove247 : kCanMove250, kCanMoveLength, cm));
        CHECK(cm.options_off == (v ? 0xC94u : 0xC6Cu));
        CHECK((v ? kCanMove247 : kCanMove250)[5] == 0x8D);   // hook = the 5-byte cmp, no relative operand

        ButtonsSite bs;
        CHECK(ParseButtonsSite(v ? kButtons247 : kButtons250, kButtonsLength, bs));
        CHECK(bs.up == 0x0B);
        CHECK((v ? kButtons247 : kButtons250)[3] == 0xA1);   // hook = sub esp + mov eax,[abs]: no relative operand

        RestoreSite rs;
        CHECK(ParseRestoreSite(v ? kRestore247 : kRestore250, kRestoreLength, rs));
        CHECK(rs.category_local < 0 && rs.entry_local < 0 && rs.category_local != rs.entry_local);
        // hook = mov eax,[edi+disp32]: 6 bytes, no relative operand
        CHECK((v ? kRestore247 : kRestore250)[kRestoreHook] == 0x8B && (v ? kRestore247 : kRestore250)[kRestoreHook + 1] == 0x87);
        CHECK(Match(v ? kDecide247 : kDecide250, kDecideLength, kDecidePattern));
        // hook = movzx eax,byte [edi+4]; mov ebx,[abs]
        CHECK((v ? kDecide247 : kDecide250)[kDecideHook] == 0x0F && (v ? kDecide247 : kDecide250)[kDecideHook + 4] == 0x8B);
        EntriesSite es;
        CHECK(ParseSortSite(v ? kSort247 : kSort250, kSortLength, es) && es.begin_off == 0x20 && es.end_off == 0x24);
        std::uint32_t difficulty_off = 0;
        CHECK(ParseFollowSite(v ? kFollow247 : kFollow250, kFollowLength, difficulty_off) && difficulty_off == 4);
        CHECK((v ? kFollow247 : kFollow250)[kFollowEntryAtCall] == 0xE8);
        CHECK(FindEntrySize(v ? kEntryAt247 : kEntryAt250, kEntryAtSpan) == 0x11C);

        ChangedSite c;
        CHECK(ParseChangedSite(changed, kChangedLength, c));
        // the screen's layout differs between the two builds
        CHECK(c.current_off == (v ? 0xB3Cu : 0xB14u) && c.list_off == (v ? 0xB64u : 0xB3Cu));
        CHECK(changed[c.rebuild_call] == 0xE8);
    }

    // shapes that must be refused
    {
        OptionSite o;
        auto b = Copy(kOption250);
        b[26] ^= 1;                                      // compares another local than the one it stored
        CHECK(!ParseOptionSite(b.data(), b.size(), o));
        CHECK(!ParseOptionSite(kOption250, 20, o));

        auto r = Copy(kRange250);
        r[12] ^= 1;                                      // min and max of two different filters
        CHECK(!ParseRangeSite(r.data(), r.size()));

        Getter g;
        auto m = Copy(kMinGetter250);
        m[39] ^= 4;                                      // counts one array, reads another
        CHECK(!ParseGetter(m.data(), m.size(), g));
        m = Copy(kMinGetter250);
        m[48] = 0x24;                                    // field outside the record
        CHECK(!ParseGetter(m.data(), m.size(), g));

        ChangedSite c;
        auto ch = Copy(kChanged250);
        ch[34] ^= 1;                                     // type check and rebuild on two different lists
        CHECK(!ParseChangedSite(ch.data(), ch.size(), c));
    }

    // our category's name keeps the game's prefix
    {
        char out[64];
        DecimalName("LEVEL 14", 143, out, sizeof(out));
        CHECK(std::strcmp(out, "LEVEL 14.3") == 0);
        DecimalName("LEVEL 9\xEF\xBC\x8B", 95, out, sizeof(out));   // "LEVEL 9+" with the full-width plus
        CHECK(std::strcmp(out, "LEVEL 9.5") == 0);
        DecimalName("NIVEAU DE JEU 15", 150, out, sizeof(out));
        CHECK(std::strcmp(out, "NIVEAU DE JEU 15.0") == 0);
        DecimalName("OFF", 10, out, sizeof(out));
        CHECK(std::strcmp(out, "1.0") == 0);
    }

    // the filter the LEVEL category takes for a decimal (ranges of the real table)
    {
        const std::uint32_t mins[] = {0, 100, 150, 600, 650, 700, 750, 1400, 1450, 1500, 1550, 1600};
        const std::uint32_t maxs[] = {0, 199, 199, 699, 699, 749, 799, 1449, 1499, 1549, 1599, 1649};
        CHECK(FilterFor(mins, maxs, 12, 143) == 7);     // 14.3 -> LEVEL 14
        CHECK(FilterFor(mins, maxs, 12, 147) == 8);     // 14.7 -> LEVEL 14+
        CHECK(FilterFor(mins, maxs, 12, 145) == 8);
        CHECK(FilterFor(mins, maxs, 12, 17) == 1);      // 1.7 -> LEVEL 1 (its range holds 1.5 to 1.9, 1+ unused)
        CHECK(FilterFor(mins, maxs, 12, 68) == 3);
        CHECK(FilterFor(mins, maxs, 12, 75) == 6);
        CHECK(FilterFor(mins, maxs, 12, 160) == 11);
        CHECK(FilterFor(mins, maxs, 12, 200) == -1);    // no such level
    }

    // the same chart in another category: music id and difficulty
    {
        std::uint8_t entries[3 * 16] = {};
        const std::uint32_t ids[3] = {100, 200, 200};
        const std::uint8_t difficulties[3] = {3, 2, 3};
        for (int i = 0; i < 3; ++i) {
            std::memcpy(entries + i * 16, &ids[i], 4);
            entries[i * 16 + 4] = difficulties[i];
        }
        CHECK(FindChart(entries, 3, 16, 4, 200, 3) == 2);
        CHECK(FindChart(entries, 3, 16, 4, 200, 2) == 1);
        CHECK(FindChart(entries, 3, 16, 4, 300, 3) == -1);
        CHECK(FindChart(entries, 0, 16, 4, 100, 3) == -1);
    }

    // a filter that is neither the first nor the last of the table
    CHECK(MiddleFilter(32) == 16 && MiddleFilter(3) == 1 && MiddleFilter(2) == 0 && MiddleFilter(0) == 0);

    // level ranges of one decimal, and following the LEVEL category
    CHECK(DecimalMin(143) == 1430 && DecimalMax(143) == 1439);
    CHECK(DecimalMin(10) == 100 && DecimalMax(10) == 109);
    CHECK(SyncTenths(143, 1400) == 143);                 // LEVEL 14: 14.3 kept
    CHECK(SyncTenths(143, 1450) == 143);                 // LEVEL 14+: still the 14s
    CHECK(SyncTenths(143, 1500) == 150);                 // LEVEL 15: starts at 15.0
    CHECK(SyncTenths(0, 1100) == 110);                   // first use
    CHECK(SyncTenths(149, 1350) == 130);

    // 2.55: other registers, bigger categories
    {
        OptionSite o;
        CHECK(ParseOptionSite(kOption255, sizeof(kOption255), o) && o.index_off == 0x5C && kOption255[o.options_call] == 0xE8);
        ChangedSite c;
        CHECK(ParseChangedSite(kChanged255, sizeof(kChanged255), c) && c.current_off == 0xC10 && c.list_off == 0xC38);
        CanMoveSite m;
        CHECK(ParseCanMoveSite(kCanMove255, sizeof(kCanMove255), m) && m.screen_in_edi && m.options_off == 0xD6C);
        RestoreSite r;
        CHECK(ParseRestoreSite(kRestore255, sizeof(kRestore255), r));
        CHECK(r.entry_local == -0x18 && r.category_local == -0x20 && r.list_off == 0xC38);
        CHECK(kRestore255[r.hook] == 0x8B && kRestore255[r.hook + 1] == 0x83);
        CHECK(CategorySize(kCategorySize255, sizeof(kCategorySize255)) == 0x3C);
    }

    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
