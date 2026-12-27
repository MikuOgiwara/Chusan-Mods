#include "fit.h"
#include "real_bytes.h"

#include <cmath>
#include <cstdio>
#include <cstring>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// screen position of a point through a camera matrix (register r = input component r)
static void Project(const float* m, const float* p, float& x, float& y) {
    float o[4] = {};
    for (int c = 0; c < 4; ++c) o[c] = p[0] * m[c] + p[1] * m[4 + c] + p[2] * m[8 + c] + m[12 + c];
    x = o[0] / o[3];
    y = o[1] / o[3];
}

int main() {
    using namespace sf;

    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* frame = v ? kFrame247 : kFrame250;
        CHECK(CheckFrameSite(frame, kFrameLength));
        // the hook rewrites 8 bytes: push, push, mov, cmp byte [esi+x],0 - then a new instruction
        CHECK(frame[0] == 0x53 && frame[1] == 0x56 && frame[2] == 0x8B && frame[4] == 0x80 && frame[8] == 0x8B);
        std::uint8_t bad[kFrameLength];
        std::memcpy(bad, frame, sizeof(bad));
        bad[0] = 0xE9;  // already hooked by something else
        CHECK(!CheckFrameSite(bad, sizeof(bad)));
        CHECK(!CheckFrameSite(frame, kFrameLength - 1));
    }

    CHECK(CheckFrameSite(kFrame255, sizeof(kFrame255)));

    // settings -> change
    Settings s;
    CHECK(MakeFit(s).identity());
    s.screen_inches = 24.0f;
    Fit f = MakeFit(s);
    CHECK(Near(f.sx, 32.0f / 24.0f) && Near(f.sy, 1.0f) && Near(f.oy, 0.0f));
    s.height_percent = 0;  // same as the width, bottom of the screen kept
    f = MakeFit(s);
    CHECK(Near(f.sy, f.sx) && Near(f.oy, -1.0f * (1.0f - f.sy)));
    s.width_percent = 120;
    s.height_percent = 80;
    s.anchor_percent = 100;  // top kept
    s.shift_percent = 5;
    f = MakeFit(s);
    CHECK(Near(f.sx, 1.2f) && Near(f.sy, 0.8f) && Near(f.oy, 1.0f * (1.0f - 0.8f) + 0.1f));
    s.screen_inches = 1.0f;
    s.width_percent = 0;
    CHECK(Near(MakeFit(s).sx, 3.2f));  // clamped to 10 inches

    // a perspective camera, tilted: recognised, and every point lands where the change says
    const float camera[16] = {0.8f, 0, 0, 0,  0, 1.2f, 0.5f, 0.5f,  0, -0.7f, 0.9f, 0.9f,  0.1f, -3.0f, 40.0f, 41.0f};
    const float flat[16] = {2.0f, 0, 0, 0,  0, -2.0f, 0, 0,  0, 0, 1, 0,  -1, 1, 0, 1};
    const float identity[16] = {1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1};
    CHECK(LooksLikeCamera(camera) && !LooksLikeCamera(flat) && !LooksLikeCamera(identity));

    float changed[16];
    std::memcpy(changed, camera, sizeof(changed));
    Apply(changed, f);
    CHECK(LooksLikeCamera(changed));
    const float points[3][3] = {{0, 0, 0}, {8.0f, 0, -20.0f}, {-8.0f, 3.0f, 60.0f}};
    for (const float* p : points) {
        float x0, y0, x1, y1;
        Project(camera, p, x0, y0);
        Project(changed, p, x1, y1);
        CHECK(Near(x1, f.sx * x0 + f.ox) && Near(y1, f.sy * y0 + f.oy));
    }
    // depth and w untouched
    for (int r = 0; r < 4; ++r) CHECK(changed[r * 4 + 2] == camera[r * 4 + 2] && changed[r * 4 + 3] == camera[r * 4 + 3]);

    // the anchor does not move
    Settings a;
    a.width_percent = 100;
    a.height_percent = 150;
    a.anchor_percent = 25;
    f = MakeFit(a);
    CHECK(Near(f.sy * -0.5f + f.oy, -0.5f));

    std::printf(g_fail ? "%d FAILED\n" : "all screenfit checks passed\n", g_fail);
    return g_fail ? 1 : 0;
}
