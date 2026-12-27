#pragma once

// A seventh image for the song tile frame, reserved to the random tiles.
// Pure functions on file contents (unit-tested on the game's real files):
//  - the texture atlas gets the new frame in an unused area;
//  - the layout file (.srd) gets one more crop of that texture and one more
//    pattern on the tile's frame cast.
// Nothing is written unless every check passes.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace br::layout {

using Bytes = std::vector<std::uint8_t>;

constexpr const char* kAtlasName = "CHU_UI_Common_select_box_00";
constexpr const char* kAtlasFile = "CHU_UI_Common_select_box_00.dds";
constexpr const char* kLayoutFile = "CHU_UI_Select_00_v10.srd";

// Where the new frame goes in the atlas (pixels). The art was made for this
// atlas: 2048 x 2352, frames of 438 x 584.
constexpr std::uint32_t kAtlasWidth = 2048, kAtlasHeight = 2352;
constexpr std::uint32_t kFrameWidth = 438, kFrameHeight = 584;
constexpr std::uint32_t kRegionX = 440, kRegionY = 1764, kRegionWidth = 440, kRegionHeight = 584;  // block aligned
// The frame it is made from: the WORLD'S END one, same x alignment, so its
// compressed blocks are copied as they are; only the rows of the name change.
constexpr std::uint32_t kSourceX = 440, kSourceY = 588;
constexpr std::uint32_t kBandRow = 88, kBandRows = 14;  // in 4-pixel block rows, from the top of the frame
constexpr std::uint16_t kCropLeft = 442, kCropTop = 1764, kCropRight = 880, kCropBottom = 2348;
constexpr std::uint32_t kFramePatterns = 6;  // one per difficulty before the patch; ours becomes pattern 6

inline std::uint16_t Rd16(const Bytes& d, std::size_t o) {
    return static_cast<std::uint16_t>(d[o] | (d[o + 1] << 8));
}
inline std::uint32_t Rd32(const Bytes& d, std::size_t o) {
    return static_cast<std::uint32_t>(Rd16(d, o)) | (static_cast<std::uint32_t>(Rd16(d, o + 2)) << 16);
}
inline void Wr16(Bytes& d, std::size_t o, std::uint32_t v) {
    d[o] = static_cast<std::uint8_t>(v);
    d[o + 1] = static_cast<std::uint8_t>(v >> 8);
}
inline void Wr32(Bytes& d, std::size_t o, std::uint32_t v) {
    Wr16(d, o, v & 0xFFFF);
    Wr16(d, o + 2, v >> 16);
}

// ---- texture atlas (DDS, DXT5) -------------------------------------------

constexpr std::size_t kDdsHeader = 128;

// Builds the new frame in the atlas: the blocks of the source frame, then
// `band` (DXT5, kRegionWidth/4 x kBandRows blocks, row by row) over the rows
// of the name. Refused when the file is not the expected atlas or the area
// is not empty (fully transparent).
inline bool PatchAtlas(const Bytes& in, const std::uint8_t* band, std::size_t band_size, Bytes& out,
                       std::string& why) {
    const std::size_t per_row = kAtlasWidth / 4, rows = kAtlasHeight / 4;
    if (in.size() < kDdsHeader + per_row * rows * 16 || std::memcmp(in.data(), "DDS ", 4) != 0 ||
        std::memcmp(in.data() + 84, "DXT5", 4) != 0) {
        why = "not a DXT5 texture";
        return false;
    }
    if (Rd32(in, 12) != kAtlasHeight || Rd32(in, 16) != kAtlasWidth) {
        why = "the atlas does not have the expected size";
        return false;
    }
    const std::size_t region_w = kRegionWidth / 4, region_h = kRegionHeight / 4;
    if (band_size != region_w * kBandRows * 16 || kBandRow + kBandRows > region_h) {
        why = "art of the wrong size";
        return false;
    }
    auto at = [&](std::size_t px, std::size_t py, std::size_t row) {
        return kDdsHeader + ((py / 4 + row) * per_row + px / 4) * 16;
    };
    for (std::size_t y = 0; y < region_h; ++y) {
        for (std::size_t x = 0; x < region_w; ++x) {
            const std::size_t o = at(kRegionX, kRegionY, y) + x * 16;
            if (in[o] != 0 || in[o + 1] != 0) {  // both alpha endpoints 0 = transparent block
                why = "the area of the atlas is not empty";
                return false;
            }
        }
    }
    out = in;
    for (std::size_t y = 0; y < region_h; ++y) {
        std::memcpy(out.data() + at(kRegionX, kRegionY, y), in.data() + at(kSourceX, kSourceY, y), region_w * 16);
    }
    for (std::size_t y = 0; y < kBandRows; ++y) {
        std::memcpy(out.data() + at(kRegionX, kRegionY, kBandRow + y), band + y * region_w * 16, region_w * 16);
    }
    return true;
}

// ---- layout file (.srd) --------------------------------------------------
//
// "VTBF" header (0x10 bytes), then chunks: "vtc0", u32 size, then `size`
// bytes: a 4-char tag, 2 bytes, u16 entry count, entries.
//   TEX  : 62 09 <u32>  61 02 <len> <name>  40 06 <w>  41 06 <h>  63 06 <crop count>
//   CROP : per crop  65 45 02 <left> <top> <right> <bottom>   (u16), follows its TEX
//   CIMG : image cast; ... 45 06 <pattern count> ...
//   CREF : per pattern  4A 45 00 <texture index> <crop index>  (u16), follows its CIMG

struct Chunk {
    std::size_t pos = 0;      // of "vtc0"
    std::uint32_t size = 0;   // of the body
    char tag[5] = {};
    std::size_t body() const { return pos + 8; }
    std::size_t end() const { return pos + 8 + size; }
};

inline bool Walk(const Bytes& d, std::vector<Chunk>& out) {
    if (d.size() < 0x18 || std::memcmp(d.data(), "VTBF", 4) != 0) return false;
    std::size_t pos = 0x10;
    while (pos < d.size()) {
        if (pos + 12 > d.size() || std::memcmp(d.data() + pos, "vtc0", 4) != 0) return false;
        Chunk c;
        c.pos = pos;
        c.size = Rd32(d, pos + 4);
        if (c.size < 8 || c.end() > d.size()) return false;
        std::memcpy(c.tag, d.data() + pos + 8, 4);
        out.push_back(c);
        pos = c.end();
    }
    return true;
}

inline bool Is(const Chunk& c, const char* tag) {
    return std::memcmp(c.tag, tag, 4) == 0;
}
inline std::uint16_t Count(const Bytes& d, const Chunk& c) {
    return Rd16(d, c.body() + 6);
}

struct Texture {
    std::string name;
    std::uint32_t width = 0, height = 0, crops = 0;
    std::size_t crop_count_at = 0;  // file offset of the crop count
};

inline bool ParseTexture(const Bytes& d, const Chunk& c, Texture& out) {
    std::size_t o = c.body() + 8;
    const std::size_t end = c.end();
    if (o + 6 > end || d[o] != 0x62 || d[o + 1] != 0x09) return false;
    o += 6;
    if (o + 3 > end || d[o] != 0x61 || d[o + 1] != 0x02) return false;
    const std::size_t len = d[o + 2];
    o += 3;
    if (o + len + 12 > end) return false;
    out.name.assign(reinterpret_cast<const char*>(d.data() + o), len);
    o += len;
    if (d[o] != 0x40 || d[o + 1] != 0x06 || d[o + 4] != 0x41 || d[o + 5] != 0x06 || d[o + 8] != 0x63 || d[o + 9] != 0x06) {
        return false;
    }
    out.width = Rd16(d, o + 2);
    out.height = Rd16(d, o + 6);
    out.crops = Rd16(d, o + 10);
    out.crop_count_at = o + 10;
    return true;
}

struct Rect {
    std::uint16_t left, top, right, bottom;
};

constexpr std::size_t kCropEntry = 11, kRefEntry = 7;

inline bool ReadCrops(const Bytes& d, const Chunk& c, std::vector<Rect>& out) {
    const std::uint16_t n = Count(d, c);
    if (c.size != 8 + n * kCropEntry) return false;
    for (std::uint16_t i = 0; i < n; ++i) {
        const std::size_t o = c.body() + 8 + i * kCropEntry;
        if (d[o] != 0x65 || d[o + 1] != 0x45 || d[o + 2] != 0x02) return false;
        out.push_back({Rd16(d, o + 3), Rd16(d, o + 5), Rd16(d, o + 7), Rd16(d, o + 9)});
    }
    return true;
}

inline bool Overlap(const Rect& a, const Rect& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

// Adds the crop and the pattern. `pattern` = index of the new pattern on the
// tile frame cast.
inline bool PatchLayout(const Bytes& in, Bytes& out, std::uint32_t& pattern, std::string& why) {
    std::vector<Chunk> chunks;
    if (!Walk(in, chunks)) {
        why = "not a layout file";
        return false;
    }
    const Rect added = {kCropLeft, kCropTop, kCropRight, kCropBottom};

    // the atlas entry holding the difficulty frames: 6 crops of the frame size
    int texture_index = -1, texture_chunk = -1, ordinal = 0;
    for (std::size_t i = 0; i < chunks.size(); ++i) {
        if (!Is(chunks[i], "TEX ")) continue;
        Texture t;
        const int index = ordinal++;
        if (!ParseTexture(in, chunks[i], t) || t.name != kAtlasName) continue;
        if (i + 1 >= chunks.size() || !Is(chunks[i + 1], "CROP")) continue;
        std::vector<Rect> crops;
        if (!ReadCrops(in, chunks[i + 1], crops) || crops.size() != t.crops) {
            why = "unexpected crop list";
            return false;
        }
        for (const Rect& r : crops) {
            if (Overlap(r, added)) {
                why = "the area is already used by the layout (already patched?)";
                return false;
            }
        }
        if (t.width != kAtlasWidth || t.height != kAtlasHeight || t.crops != kFramePatterns) continue;
        bool frames = true;
        for (const Rect& r : crops) {
            frames = frames && static_cast<std::uint32_t>(r.right - r.left) == kFrameWidth &&
                     static_cast<std::uint32_t>(r.bottom - r.top) == kFrameHeight;
        }
        if (!frames) continue;
        if (texture_chunk >= 0) {
            why = "two candidate atlas entries";
            return false;
        }
        texture_index = index;
        texture_chunk = static_cast<int>(i);
    }
    if (texture_chunk < 0) {
        why = "the difficulty frames were not found in the layout";
        return false;
    }

    // the cast showing them: its 6 patterns are the 6 crops, in order
    int ref_chunk = -1;
    std::size_t pattern_count_at = 0;
    for (std::size_t i = 1; i < chunks.size(); ++i) {
        if (!Is(chunks[i], "CREF") || !Is(chunks[i - 1], "CIMG")) continue;
        if (Count(in, chunks[i]) != kFramePatterns || chunks[i].size != 8 + kFramePatterns * kRefEntry) continue;
        bool ours = true;
        for (std::uint32_t k = 0; k < kFramePatterns && ours; ++k) {
            const std::size_t o = chunks[i].body() + 8 + k * kRefEntry;
            ours = in[o] == 0x4A && in[o + 1] == 0x45 && in[o + 2] == 0x00 &&
                   Rd16(in, o + 3) == static_cast<std::uint16_t>(texture_index) && Rd16(in, o + 5) == k;
        }
        if (!ours) continue;
        // pattern count of the image cast: 45 06 <count>
        std::size_t at = 0;
        for (std::size_t o = chunks[i - 1].body() + 8; o + 4 <= chunks[i - 1].end(); ++o) {
            if (in[o] == 0x45 && in[o + 1] == 0x06 && Rd16(in, o + 2) == kFramePatterns) at = o + 2;
        }
        if (!at) continue;
        if (ref_chunk >= 0) {
            why = "two casts show the difficulty frames";
            return false;
        }
        ref_chunk = static_cast<int>(i);
        pattern_count_at = at;
    }
    if (ref_chunk < 0) {
        why = "the tile frame cast was not found in the layout";
        return false;
    }
    if (ref_chunk > texture_chunk) {
        why = "unexpected chunk order";
        return false;
    }

    Texture t;
    ParseTexture(in, chunks[texture_chunk], t);
    const Chunk& crop = chunks[texture_chunk + 1];
    const Chunk& ref = chunks[ref_chunk];

    out = in;
    // later in the file first, so the earlier offsets stay valid
    std::uint8_t crop_entry[kCropEntry] = {0x65, 0x45, 0x02};
    crop_entry[3] = static_cast<std::uint8_t>(kCropLeft);
    crop_entry[4] = static_cast<std::uint8_t>(kCropLeft >> 8);
    crop_entry[5] = static_cast<std::uint8_t>(kCropTop);
    crop_entry[6] = static_cast<std::uint8_t>(kCropTop >> 8);
    crop_entry[7] = static_cast<std::uint8_t>(kCropRight);
    crop_entry[8] = static_cast<std::uint8_t>(kCropRight >> 8);
    crop_entry[9] = static_cast<std::uint8_t>(kCropBottom);
    crop_entry[10] = static_cast<std::uint8_t>(kCropBottom >> 8);
    out.insert(out.begin() + static_cast<std::ptrdiff_t>(crop.end()), crop_entry, crop_entry + kCropEntry);
    Wr32(out, crop.pos + 4, crop.size + static_cast<std::uint32_t>(kCropEntry));
    Wr16(out, crop.body() + 6, kFramePatterns + 1);
    Wr16(out, t.crop_count_at, kFramePatterns + 1);

    std::uint8_t ref_entry[kRefEntry] = {0x4A, 0x45, 0x00};
    ref_entry[3] = static_cast<std::uint8_t>(texture_index);
    ref_entry[4] = static_cast<std::uint8_t>(texture_index >> 8);
    ref_entry[5] = static_cast<std::uint8_t>(kFramePatterns);
    ref_entry[6] = 0;
    out.insert(out.begin() + static_cast<std::ptrdiff_t>(ref.end()), ref_entry, ref_entry + kRefEntry);
    Wr32(out, ref.pos + 4, ref.size + static_cast<std::uint32_t>(kRefEntry));
    Wr16(out, ref.body() + 6, kFramePatterns + 1);
    Wr16(out, pattern_count_at, kFramePatterns + 1);

    pattern = kFramePatterns;
    return true;
}

// Case-insensitive "path ends with this file name".
inline bool EndsWithFile(const char* path, const char* file) {
    const std::size_t n = std::strlen(path), m = std::strlen(file);
    if (n < m) return false;
    for (std::size_t i = 0; i < m; ++i) {
        char a = path[n - m + i], b = file[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return n == m || path[n - m - 1] == '\\' || path[n - m - 1] == '/';
}

}  // namespace br::layout
