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
    using namespace ar::sites;

    // every site on both builds
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* ended = v ? kEnded247 : kEnded250;
        const std::uint8_t* flag = v ? kFlag247 : kFlag250;
        const std::uint8_t* tick = v ? kTick247 : kTick250;
        const std::uint8_t* init = v ? kInit247 : kInit250;

        EndedSite e;
        CHECK(ParseEndedSite(ended, kEndedLength, e));
        CHECK(e.judged_off == 0x18 && e.skip_off == 0x350);
        CHECK(e.mode_off[0] == 0x876 && e.mode_off[1] == 0x875 && e.mode_off[2] == 0x874);
        CHECK(ended[kEndedJudgedCall] == 0xE8 && ended[kEndedFlagCall] == 0xE8);

        std::uint32_t flag_off = 0;
        CHECK(ParseFlagGetter(flag, kFlagLength, flag_off) && flag_off == 0x2A8);

        TickSite t;
        CHECK(ParseTickSite(tick, kTickLength, t));
        CHECK(t.state_off == 0x10 && t.next_off == 0x14 && t.init_slot == 4);

        CHECK(Match(init, kInitLength, kInitPattern));
        CHECK(init[5] == 0x8B);  // 5 bytes of pushes / mov, then the next instruction
    }

    // 2.55: the three modes tested one by one
    {
        EndedSite e;
        CHECK(ParseEndedSite(kEnded255, sizeof(kEnded255), e));
        CHECK(e.mode_off[0] == 0x888 && e.mode_off[1] == 0x889 && e.mode_off[2] == 0x88A && kEnded255[e.flag_call] == 0xE8);
    }

    // shapes that must be refused
    {
        EndedSite e;
        auto en = Copy(kEnded250);
        en[53] = 0x8B;                                    // no `lea ecx,[esi+skip]`
        CHECK(!ParseEndedSite(en.data(), en.size(), e));

        TickSite t;
        auto ti = Copy(kTick250);
        ti[17] ^= 4;                                      // tests one field, applies another
        CHECK(!ParseTickSite(ti.data(), ti.size(), t));
        ti = Copy(kTick250);
        ti[41] = 0x12;                                    // not a vtable slot
        CHECK(!ParseTickSite(ti.data(), ti.size(), t));

        std::uint32_t off = 0;
        const std::uint8_t other[] = {0x8A, 0x41, 0x10, 0xC3, 0, 0, 0};
        CHECK(!ParseFlagGetter(other, sizeof(other), off));
    }

    // when the track restarts
    CHECK(Decide(true, false, false, false, false, 0, 0) == Action::Restart);
    CHECK(Decide(true, false, false, false, false, 50, 0) == Action::Restart);   // no limit
    CHECK(Decide(false, false, false, false, false, 0, 0) == Action::None);      // still playing
    CHECK(Decide(true, true, false, false, false, 0, 0) == Action::None);        // every note judged: a normal end
    CHECK(Decide(true, false, true, false, false, 0, 0) == Action::None);        // course: ends on its life
    CHECK(Decide(true, false, false, true, false, 0, 0) == Action::None);        // versus
    CHECK(Decide(true, false, false, false, true, 0, 0) == Action::None);        // synchronised end
    CHECK(Decide(true, false, false, false, false, 2, 3) == Action::Restart);
    CHECK(Decide(true, false, false, false, false, 3, 3) == Action::None);       // limit reached

    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
