#pragma once

// Pure parts of screenfit: the game code shape it relies on and the maths of
// the picture change, unit-tested (tests/fit_test.cpp) on the real bytes of
// every supported build. Nothing version-specific is stored.

#include <chusan/code.h>

#include <cstddef>
#include <cstdint>

namespace sf {

// projGame::PlayMusic, the function the game calls once per frame while a
// track is on screen (ecx = PlayMusic):
//   push ebx; push esi; mov esi,ecx; cmp byte [esi+paused],0   <- hooked (8 bytes, whole instructions)
//   mov ebx,[esi+state]; jne skip
//   mov eax,[esi]; inc dword [esi+frames]; call [eax+tick]
//   mov eax,[esi]; mov ecx,esi; call [eax+update]
inline constexpr const char* kFramePattern =
    "53 56 8B F1 80 7E ?? 00 8B 5E ?? 75 ?? 8B 06 FF 46 ?? FF 50 ?? 8B 06 8B CE FF 50 ??";
// 2.55: the same with ebp saved too and PlayMusic in edi (hooked at 9 bytes, whole instructions)
inline constexpr const char* kFrameEdiPattern =
    "53 55 57 8B F9 80 7F ?? 00 8B 5F ?? 75 ?? 8B 07 FF 47 ?? FF 50 ?? 8B 07 8B CF FF 50 ??";
inline constexpr std::size_t kFrameLength = 29;  // enough for both
inline constexpr std::uint32_t kMaxSlots = 8;

inline bool CheckFrameSite(const std::uint8_t* c, std::size_t n) {
    if (n < kFrameLength) return false;
    if (chusan::code::match(c, n, kFrameEdiPattern)) ++c;  // same offsets, one byte later
    else if (!chusan::code::match(c, n, kFramePattern)) return false;
    // the two calls go through the object's own vtable
    return c[20] % 4 == 0 && c[27] % 4 == 0 && c[20] != c[27] && c[20] < 0x80 && c[27] < 0x80;
}

// The change, in screen space (x and y from -1 to 1, y up):
//   x' = sx * x + ox,  y' = sy * y + oy
struct Fit {
    float sx = 1.0f, sy = 1.0f, ox = 0.0f, oy = 0.0f;
    bool identity() const { return sx == 1.0f && sy == 1.0f && ox == 0.0f && oy == 0.0f; }
};

inline constexpr float kDesignInches = 32.0f;

struct Settings {
    float screen_inches = kDesignInches;
    int width_percent = 0;    // 0 = from screen_inches
    int height_percent = 100; // 0 = same as the width
    int anchor_percent = 0;   // height on the screen that does not move when the height changes, 0 = bottom
    int shift_percent = 0;    // moves the field up, in percent of the screen height
};

inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

inline Fit MakeFit(const Settings& s) {
    Fit f;
    const float inches = Clamp(s.screen_inches, 10.0f, 100.0f);
    f.sx = s.width_percent > 0 ? s.width_percent / 100.0f : kDesignInches / inches;
    f.sy = s.height_percent > 0 ? s.height_percent / 100.0f : f.sx;
    f.sx = Clamp(f.sx, 0.25f, 4.0f);
    f.sy = Clamp(f.sy, 0.25f, 4.0f);
    const float anchor = Clamp(static_cast<float>(s.anchor_percent), 0.0f, 100.0f) / 50.0f - 1.0f;
    f.oy = anchor * (1.0f - f.sy) + Clamp(static_cast<float>(s.shift_percent), -100.0f, 100.0f) / 50.0f;
    return f;
}

// A camera matrix as the game gives it to the vertex shaders: 4 registers,
// register r = what input component r adds to (x, y, z, w) of the output.
// The 2D interface and object / bone matrices keep w = (0, 0, 0, 1).
inline bool LooksLikeCamera(const float* m) {
    if (m[3] == 0.0f && m[7] == 0.0f && m[11] == 0.0f && m[15] == 1.0f) return false;
    return m[0] != 0.0f && m[5] != 0.0f && m[1] == 0.0f && m[2] == 0.0f;
}

// The screen position is x/w, y/w: the change is applied before the divide.
inline void Apply(float* m, const Fit& f) {
    for (int r = 0; r < 4; ++r) {
        const float w = m[r * 4 + 3];
        m[r * 4 + 0] = f.sx * m[r * 4 + 0] + f.ox * w;
        m[r * 4 + 1] = f.sy * m[r * 4 + 1] + f.oy * w;
    }
}

}  // namespace sf
