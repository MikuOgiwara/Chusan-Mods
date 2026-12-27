#pragma once

namespace fm::tracknum {

// Tracks 10 and up have glued digits in the game's track label (it was made
// for 1 to 4): widens the label's digit gap by `extra_gap` (0 = leave it).
bool Install(int extra_gap);

} // namespace fm::tracknum
