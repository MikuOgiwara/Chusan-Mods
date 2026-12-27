// The 32 touch cells of the slider, as the game sees them - works with the
// cabinet's slider, a chuniio controller or segatools' keyboard emulation.
//
// A mid-hook on the copy of the slider state (`movups xmm0, [edx+0x13]`, its
// second half; signature unique on 2.47, 2.50 and 2.55) reads the 32
// pressure bytes each time the game updates them. Cell n is byte n-1 of that
// block, numbered right to left alternating top/bottom (mapped live on a
// cabinet): 1 = top of the rightmost key, 2 = its bottom, 3 = top of the next
// key to the left, ... slider_diag=1 logs which cells are held.

#pragma once

#include <cstdint>

struct ModAPI;

namespace qr::slider {

bool init(const ModAPI* api);

// Bit n-1 set = cell n held (pressure >= slider_threshold).
std::uint32_t pressed_mask();

// Render thread, once per frame: diagnostic logging only.
void on_frame();

} // namespace qr::slider
