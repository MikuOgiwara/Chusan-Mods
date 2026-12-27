#pragma once

#include <chusan/modapi.h>

namespace br::skin {

// The tiles' own frame ("RANDOM"): registers an asset resolver that hands the
// game a patched copy of the song select layout and of the tile frame atlas
// (see layout.h), written to mods\betterrandom_cache\ the first time the
// game opens them.
void Install(const ModAPI* api);

// Pattern of the frame cast to use for our tiles; -1 until the game has
// loaded both patched files (the tiles then keep the look of their difficulty).
int Pattern();

}  // namespace br::skin
