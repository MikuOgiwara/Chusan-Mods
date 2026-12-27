// Checks the layout / atlas patch on the game's real files (2.50 and 2.47
// data folders of the development machine). A missing file is skipped.

#include "layout.h"
#include "tile_art.inc"

#include <cstdio>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

using namespace br::layout;

static bool Load(const std::string& path, Bytes& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize(static_cast<std::size_t>(n));
    const bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

// Arguments: one or more <game>\data\surfboard\ folders, with the last backslash.
int main(int argc, char** argv) {
    int checked = 0;
    for (int a = 1; a < argc; ++a) {
        const char* root = argv[a];
        Bytes srd, dds;
        if (!Load(std::string(root) + "play\\select\\" + kLayoutFile, srd) ||
            !Load(std::string(root) + "texture\\" + kAtlasFile, dds)) {
            std::printf("skipped (files not found): %s\n", root);
            continue;
        }
        ++checked;
        std::string why;

        // layout: one more crop, one more pattern, still a valid chunk chain
        Bytes patched;
        std::uint32_t pattern = 0;
        CHECK(PatchLayout(srd, patched, pattern, why));
        if (!why.empty()) std::printf("  layout: %s\n", why.c_str());
        CHECK(pattern == kFramePatterns);
        CHECK(patched.size() == srd.size() + kCropEntry + kRefEntry);
        std::vector<Chunk> before, after;
        CHECK(Walk(srd, before) && Walk(patched, after));
        CHECK(before.size() == after.size());
        int crops7 = 0, refs7 = 0;
        for (std::size_t i = 0; i < after.size() && i < before.size(); ++i) {
            CHECK(std::memcmp(after[i].tag, before[i].tag, 4) == 0);
            if (after[i].size == before[i].size) continue;
            if (Is(after[i], "CROP")) {
                std::vector<Rect> r;
                CHECK(ReadCrops(patched, after[i], r) && r.size() == kFramePatterns + 1);
                CHECK(r.back().left == kCropLeft && r.back().top == kCropTop && r.back().right == kCropRight &&
                      r.back().bottom == kCropBottom);
                Texture t;
                CHECK(ParseTexture(patched, after[i - 1], t) && t.crops == kFramePatterns + 1 && t.name == kAtlasName);
                ++crops7;
            } else if (Is(after[i], "CREF")) {
                CHECK(Count(patched, after[i]) == kFramePatterns + 1);
                const std::size_t o = after[i].end() - kRefEntry;
                CHECK(Rd16(patched, o + 5) == kFramePatterns);                // new pattern -> new crop
                CHECK(Rd16(patched, o + 3) == Rd16(patched, o + 3 - kRefEntry));  // same texture as the others
                ++refs7;
            } else {
                CHECK(false);  // no other chunk may change size
            }
        }
        CHECK(crops7 == 1 && refs7 == 1);

        // never patched twice
        Bytes again;
        CHECK(!PatchLayout(patched, again, pattern, why));

        // atlas: the area is empty before, holds the art after, nothing else changes
        Bytes atlas;
        why.clear();
        CHECK(PatchAtlas(dds, kTileBlocks, sizeof(kTileBlocks), atlas, why));
        if (!why.empty()) std::printf("  atlas: %s\n", why.c_str());
        CHECK(atlas.size() == dds.size());
        std::size_t changed = 0;
        for (std::size_t i = 0; i < atlas.size() && i < dds.size(); ++i) changed += atlas[i] != dds[i];
        CHECK(changed > 1000 && changed <= (kRegionWidth / 4) * (kRegionHeight / 4) * 16);
        // outside the name band the new frame is the game's WORLD'S END frame, block for block
        const std::size_t per_row = kAtlasWidth / 4;
        const std::size_t src = kDdsHeader + (kSourceY / 4 * per_row + kSourceX / 4) * 16;
        const std::size_t dst = kDdsHeader + (kRegionY / 4 * per_row + kRegionX / 4) * 16;
        CHECK(std::memcmp(atlas.data() + dst, dds.data() + src, (kRegionWidth / 4) * 16) == 0);
        const std::size_t band = dst + kBandRow * per_row * 16;
        CHECK(std::memcmp(atlas.data() + band, kTileBlocks, (kRegionWidth / 4) * 16) == 0);
        CHECK(std::memcmp(atlas.data(), dds.data(), kDdsHeader) == 0);
        Bytes twice;
        CHECK(!PatchAtlas(atlas, kTileBlocks, sizeof(kTileBlocks), twice, why));       // area no longer empty
        CHECK(!PatchAtlas(dds, kTileBlocks, sizeof(kTileBlocks) - 16, twice, why));    // wrong art size
        Bytes broken = dds;
        broken[84] = 'X';
        CHECK(!PatchAtlas(broken, kTileBlocks, sizeof(kTileBlocks), twice, why));
    }
    CHECK(checked >= 1);

    // not layout files
    {
        Bytes junk(64, 0), out;
        std::uint32_t pattern = 0;
        std::string why;
        CHECK(!PatchLayout(junk, out, pattern, why));
        CHECK(!PatchLayout(Bytes(), out, pattern, why));
    }

    CHECK(EndsWithFile("F:\\game\\data\\surfboard\\texture\\CHU_UI_Common_select_box_00.dds", kAtlasFile));
    CHECK(EndsWithFile("f:/game/data/surfboard/texture/chu_ui_common_select_box_00.DDS", kAtlasFile));
    CHECK(!EndsWithFile("F:\\x\\XCHU_UI_Common_select_box_00.dds", kAtlasFile));
    CHECK(!EndsWithFile("F:\\x\\CHU_UI_Common_select_box_01.dds", kAtlasFile));
    CHECK(EndsWithFile(kLayoutFile, kLayoutFile));

    std::printf(g_fail ? "%d FAILED\n" : "all passed (%d data set(s))\n", g_fail ? g_fail : checked);
    return g_fail ? 1 : 0;
}
