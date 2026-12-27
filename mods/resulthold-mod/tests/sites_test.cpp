#include "sites.h"
#include "real_bytes.h"

#include <cstdio>
#include <vector>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

int main() {
    using namespace rh::sites;

    // both timeout sites on both builds
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* a = v ? kTimeoutA247 : kTimeoutA250;
        const std::uint8_t* b = v ? kTimeoutB247 : kTimeoutB250;
        CHECK(CheckTimeoutSite(kTimeoutSites[0], a, kTimeoutSites[0].length));
        CHECK(CheckTimeoutSite(kTimeoutSites[1], b, kTimeoutSites[1].length));
        CHECK(chusan::code::length(kTimeoutSites[0].pattern) == kTimeoutSites[0].length);
        CHECK(chusan::code::length(kTimeoutSites[1].pattern) == kTimeoutSites[1].length);
        // the two patterns do not match each other's site
        CHECK(!chusan::code::match(b, kTimeoutSites[1].length, kTimeoutSites[0].pattern));
    }

    // shapes that must be refused
    {
        std::vector<std::uint8_t> c(kTimeoutA250, kTimeoutA250 + kTimeoutSites[0].length);
        c[kTimeoutSites[0].imm] = 0x99;  // another duration: not the wait step's timeout
        CHECK(!CheckTimeoutSite(kTimeoutSites[0], c.data(), c.size()));
        CHECK(!CheckTimeoutSite(kTimeoutSites[0], kTimeoutA250, 10));
    }

    // the setting
    CHECK(TimeoutFor(60) == 60000);
    CHECK(TimeoutFor(0) == kDayMs);           // no limit
    CHECK(TimeoutFor(-5) == kDayMs);
    CHECK(TimeoutFor(5) == kGameTimeoutMs);   // never shorter than the game's own
    CHECK(TimeoutFor(15) == 15000);
    CHECK(TimeoutFor(1000000) == kDayMs);

    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
