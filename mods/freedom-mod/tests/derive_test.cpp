#include "derive.h"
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
    using namespace fm::derive;

    // state machine layout, from the tick of projGame::Play
    for (const auto* tick : {kTick250, kTick247}) {
        Machine m;
        CHECK(ParseTick(tick, sizeof(kTick250), m));
        CHECK(m.state_off == 0x10);
        CHECK(m.next_off == 0x14);
        CHECK(m.terminate_slot == 6);
        CHECK(m.init_slot == 4);
    }
    {
        auto b = Copy(kTick250);
        b[17] = 0x18;                                   // reads a different field than it tests
        Machine m;
        CHECK(!ParseTick(b.data(), b.size(), m));
        b = Copy(kTick250);
        b[34] = 0x18;                                   // resets a different field than it tests
        CHECK(!ParseTick(b.data(), b.size(), m));
        b = Copy(kTick250);
        b[14] = 0x19;                                   // slot offset not a multiple of 4
        CHECK(!ParseTick(b.data(), b.size(), m));
        b = Copy(kTick250);
        b[0] = 0x55;
        CHECK(!ParseTick(b.data(), b.size(), m));
        CHECK(!ParseTick(kTick250, 20, m));             // too short
    }

    // the song list's "decided" getter: differs between 2.50 and 2.47
    {
        FlagGetter g;
        CHECK(ParseFlagGetter(kListGetter250, sizeof(kListGetter250), g));
        CHECK(g.impl_off == 8);
        CHECK(g.flag_off == 0xBFC);
        CHECK(ParseFlagGetter(kListGetter247, sizeof(kListGetter247), g));
        CHECK(g.impl_off == 8);
        CHECK(g.flag_off == 0xC24);
        auto b = Copy(kListGetter250);
        b[3] = 0x88;
        CHECK(!ParseFlagGetter(b.data(), b.size(), g));
        CHECK(!ParseFlagGetter(kListGetter250, 6, g));
        CHECK(!ParseFlagGetter(kSubAnswerPtr250, sizeof(kSubAnswerPtr250), g));  // another getter shape
    }

    // the sub-menu: "has an answer" flag, answer slot, and the answer the game accepts
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* has = v ? kSubHasAnswer247 : kSubHasAnswer250;
        const std::uint8_t* ptr = v ? kSubAnswerPtr247 : kSubAnswerPtr250;
        const std::uint8_t* site = v ? kSubSite247 : kSubSite250;
        FlagGetter g;
        CHECK(ParseFlagGetter(has, 10, g));
        CHECK(g.impl_off == 8 && g.flag_off == 0xF4);
        AnswerGetter a;
        CHECK(ParseAnswerGetter(ptr, 9, a));
        CHECK(a.impl_off == 8 && a.answer_off == 0xCC);
        int answer = -1;
        CHECK(ParseSubSite(site, 61, answer));
        CHECK(answer == 3);
    }
    {
        AnswerGetter a;
        CHECK(!ParseAnswerGetter(kSubHasAnswer250, 10, a));
        auto b = Copy(kSubSite250);
        b[58] = 0x3B;                                    // not `cmp reg, imm8`
        int answer = -1;
        CHECK(!ParseSubSite(b.data(), b.size(), answer));
        b = Copy(kSubSite250);
        b[60] = 0;                                       // answer 0 cannot be a confirm
        CHECK(!ParseSubSite(b.data(), b.size(), answer));
        CHECK(!ParseSubSite(kSubSite250, 30, answer));
    }

    // PlayMusic's cleanup of the song-select object: full preview stop + reset slot
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* stop = v ? kStopSite247 : kStopSite250;
        const std::uint8_t* body = v ? kStopBody247 : kStopBody250;
        const std::uint8_t* reset = v ? kResetSite247 : kResetSite250;
        std::uint32_t stop_obj = 0, reset_obj = 0;
        unsigned slot = 0;
        CHECK(ParseStopSite(stop, 25, stop_obj));
        CHECK(stop_obj == 0x78);
        CHECK(IsStopBody(body, 16));
        CHECK(ParseResetSite(reset, 28, reset_obj, slot));
        CHECK(reset_obj == 0x78);
        CHECK(slot == 7);
    }
    {
        std::uint32_t obj = 0;
        unsigned slot = 0;
        auto b = Copy(kStopSite250);
        b[1] = 0xE8;                                     // not 500 ms
        CHECK(!ParseStopSite(b.data(), b.size(), obj));
        CHECK(!IsStopBody(kListGetter250, sizeof(kListGetter250)));
        b = Copy(kResetSite250);
        b[7] = 0x1D;                                     // not a slot offset
        CHECK(!ParseResetSite(b.data(), b.size(), obj, slot));
    }

    // base register of `mov ecx, [reg+disp8]`
    {
        int reg = -1;
        std::uint32_t disp = 0;
        CHECK(ParseLoadEcx(kListSite250, 3, reg, disp));
        CHECK(reg == 7 && disp == 0x6C);                 // [edi+0x6C]
        CHECK(ParseLoadEcx(kListSite247, 3, reg, disp));
        CHECK(reg == 7 && disp == 0x6C);
        const std::uint8_t esp_based[] = {0x8B, 0x4C, 0x24};
        CHECK(!ParseLoadEcx(esp_based, 3, reg, disp));
        const std::uint8_t to_eax[] = {0x8B, 0x47, 0x6C};
        CHECK(!ParseLoadEcx(to_eax, 3, reg, disp));
    }

    // exactly one field of the owner points to an object of the wanted class
    {
        const std::uint32_t fields[] = {0, 0x1000, 0x2000, 0x3000, 0x2000};
        auto vt = [](std::uint32_t p, std::uint32_t& out) {
            if (p == 0x1000) { out = 0xAAAA; return true; }
            if (p == 0x2000) { out = 0xBBBB; return true; }
            return false;
        };
        std::uint32_t off = 0;
        CHECK(FindUniqueField(fields, 5, 0xAAAA, vt, off));
        CHECK(off == 4);
        CHECK(!FindUniqueField(fields, 5, 0xBBBB, vt, off));   // twice: ambiguous
        CHECK(!FindUniqueField(fields, 5, 0xCCCC, vt, off));   // absent
    }

    // dan (course): entry gate, credit/mode layout, course-select state
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* gate = v ? kGateSite247 : kGateSite250;
        const std::uint8_t* site = v ? kModeSite247 : kModeSite250;
        const std::uint8_t* normal = v ? kNormalPred247 : kNormalPred250;
        const std::uint8_t* course = v ? kCoursePred247 : kCoursePred250;
        const std::uint8_t* battle = v ? kBattlePred247 : kBattlePred250;
        const std::uint8_t* battle_gate = v ? kBattleGate247 : kBattleGate250;
        Gate g;
        CHECK(ParseGate(gate, 20, g));
        CHECK(g.played_off == 0x20);
        CHECK(g.branch == 4);
        ModeSite s;
        CHECK(ParseModeSite(site, 87, 0x14, s));
        CHECK(s.global == (v ? 0x01C78E34u : 0x01CB969Cu));
        CHECK(s.normal_state == 2 && s.course_state == 3 && s.battle_state == 10);
        Gate bg;
        CHECK(ParseBattleGate(battle_gate, 22, bg));
        CHECK(bg.played_off == 0x20 && bg.branch == 4);
        CHECK(!ParseBattleGate(gate, 20, bg));             // the dan one has another shape
        CHECK(!ParseGate(battle_gate, 22, bg));
        ModePred n, c;
        CHECK(ParseModePred(normal, 11, n));
        CHECK(ParseModePred(course, 11, c));
        CHECK(n.data_off == 4 && n.mode_off == 0x2C && n.value == 0);
        CHECK(c.data_off == 4 && c.mode_off == 0x2C && c.value == 1);
        ModePred b;
        CHECK(ParseModePred(battle, 11, b));
        CHECK(b.data_off == 4 && b.mode_off == 0x2C && b.value == 2);
    }
    {
        Gate g;
        auto b = Copy(kGateSite250);
        b[13] = 4;                                        // not reason 5
        CHECK(!ParseGate(b.data(), b.size(), g));
        b = Copy(kGateSite250);
        b[4] = 0xEB;                                      // already patched
        CHECK(!ParseGate(b.data(), b.size(), g));
        ModeSite s;
        CHECK(!ParseModeSite(kModeSite250, 87, 0x18, s)); // writes another field than next-state
        CHECK(!ParseModeSite(kModeSite250, 48, 0x14, s)); // truncated
        ModePred p;
        auto q = Copy(kCoursePred250);
        q[8] = 0x95;                                      // setne
        CHECK(!ParseModePred(q.data(), q.size(), p));
    }

    // number cast digit gap, and the track number's setter call
    for (const auto* gap : {kGapRead250, kGapRead247}) {
        GapRead g;
        CHECK(ParseGapRead(gap, kGapLength, g));
        CHECK(g.data_off == 0x0C);
        CHECK(g.gap_off == 0x76);
    }
    {
        GapRead g;
        auto b = Copy(kGapRead250);
        b[14] = 0x41;                                   // movsx through another register
        CHECK(!ParseGapRead(b.data(), b.size(), g));
        b = Copy(kGapRead250);
        b[0] = 0x3D;
        CHECK(!ParseGapRead(b.data(), b.size(), g));
        CHECK(!ParseGapRead(kGapRead250, 10, g));
    }
    for (const auto* site : {kTrackSite250, kTrackSite247}) {
        TrackSite s;
        CHECK(ParseTrackSite(site, kTrackSiteLength, s));
        CHECK(s.cast_id == 0x01080015);
    }
    {
        TrackSite s;
        auto b = Copy(kTrackSite250);
        b[23] = 0x09;                                   // layer no longer the cast's layer
        CHECK(!ParseTrackSite(b.data(), b.size(), s));
        CHECK(!ParseTrackSite(kTrackSite250, 20, s));
    }

    // wildcard matcher
    CHECK(fm::derive::Match(kListSite250, sizeof(kListSite250), fm::derive::kListSitePattern));
    CHECK(fm::derive::Match(kListSite247, sizeof(kListSite247), fm::derive::kListSitePattern));
    CHECK(fm::derive::Match(kSubSite250, sizeof(kSubSite250), fm::derive::kSubSitePattern));
    CHECK(fm::derive::Match(kSubSite247, sizeof(kSubSite247), fm::derive::kSubSitePattern));
    CHECK(!fm::derive::Match(kListSite250, sizeof(kListSite250), fm::derive::kSubSitePattern));

    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
