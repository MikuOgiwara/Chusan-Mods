#pragma once

#include <chusan/modapi.h>

namespace ts::patches {

// Shortens the two waits of the entry attention screen to `ms` (0 = the
// screen only plays its in/out animations). Both sites or none. False = not
// applied (reason in the log).
bool ApplyAttention(const ModAPI* api, int ms);

// Result screen: take the game's own "no map screen" branch every time (the
// map progress animation is never shown; progress is still saved). False =
// not applied.
bool ApplyMapSkip(const ModAPI* api);

// Attract screen intro pages (warning, logos): no wait on each page, so the
// card is accepted sooner. Written with the SDK's verified apply_patch (not
// restored on unload). False = not applied.
bool ApplyIntroSkip(const ModAPI* api);

// Puts every patched byte back (unload).
void RestoreAll();

}  // namespace ts::patches
