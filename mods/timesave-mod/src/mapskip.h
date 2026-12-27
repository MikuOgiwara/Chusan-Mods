#pragma once

#include <chusan/modapi.h>

namespace ts::mapskip {

// Map progress screen after the result. `skip`: presses the game's own SKIP
// button for the player as soon as it is usable (the screen still runs, so
// progress and rewards are applied as usual). `trace`: logs every animation
// step with the time spent in it. False = nothing installed (reason in the log).
bool Install(const ModAPI* api, bool skip, bool trace);

}  // namespace ts::mapskip
