#pragma once

namespace fm::credit {

// Resolves projGame::Play by RTTI and hooks its initFunc and per-frame tick
// (slots read from the game's code). False = nothing hooked.
// max_tracks: the credit's track count; dan / battle: allow a dan (course) /
// an online battle at any point of the credit, back to song select after it.
bool Install(int max_tracks, bool dan, bool battle);

// Undoes the code patch (dan entry check). Safe to call if nothing was applied.
void Restore();

// Any thread. Consumed (and dropped if not eligible) by the next Play tick.
void RequestExit();

// Called on the game thread once per Play tick, before a pending exit request
// is consumed. armed = an exit would be accepted right now (at song select,
// at least one track played, not already ending).
using TickListener = void (*)(bool armed);
void SetTickListener(TickListener listener);

} // namespace fm::credit
