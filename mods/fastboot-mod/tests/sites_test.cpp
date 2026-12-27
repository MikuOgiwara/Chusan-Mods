#include "sites.h"
#include "real_bytes.h"

#include <cstdio>
#include <cstring>
#include <vector>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

int main() {
    using namespace fb::sites;
    const std::size_t cut_count = sizeof(kCuts) / sizeof(kCuts[0]);

    // every site found in the real executables: accepted, and its file offset
    // matches the one computed from the PE file
    std::size_t seen = 0;
    for (const RealSite& r : kRealSites) {
        CHECK(r.cut < cut_count);
        const Cut& cut = kCuts[r.cut];
        CHECK(PatternLength(cut.pattern) == r.size);
        CHECK(CheckCut(cut, r.code, r.size));
        std::uint32_t off = 0;
        CHECK(RvaToFileOffset(r.headers, 0x400, r.rva, off));
        CHECK(off == r.file_offset);
        ++seen;

        // once cut, the site is no longer accepted (never patched twice)
        std::vector<std::uint8_t> done(r.code, r.code + r.size);
        std::memcpy(done.data() + cut.offset, cut.patched, cut.length);
        CHECK(!CheckCut(cut, done.data(), done.size()));
        CHECK(!CheckCut(cut, r.code, r.size - 1));
    }
    // 8 on 2.50, 7 on 2.47 (its last test screen wait is already patched in that exe)
    CHECK(seen == 15);

    // same length, something actually changes, and the patch stays inside the pattern
    for (const Cut& cut : kCuts) {
        CHECK(cut.length >= 1 && cut.length <= 4);
        CHECK(cut.offset + cut.length <= PatternLength(cut.pattern));
        CHECK(std::memcmp(cut.original, cut.patched, cut.length) != 0);
    }

    // headers that are not a PE image, or an address outside every section
    {
        std::uint32_t off = 0;
        std::vector<std::uint8_t> bad(kHeaders250, kHeaders250 + 0x400);
        bad[0] = 'X';
        CHECK(!RvaToFileOffset(bad.data(), bad.size(), 0x1000, off));
        CHECK(!RvaToFileOffset(kHeaders250, 0x30, 0x1000, off));
        CHECK(!RvaToFileOffset(kHeaders250, 0x400, 0x7FFFFFFF, off));
    }

    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
