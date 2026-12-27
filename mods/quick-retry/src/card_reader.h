// The card, seen the way the game sees it - works with any reader.
//
// During a song the game never asks the reader for a card (measured: the
// reader LED stays dark and AimeCtrl only runs its per-frame sync). So this
// unit does what the login screen does, through the SDK's chusan/aime.h:
//
//   start_scan()   AimeAccess::beginScan(1,1,1) - login's own request, LED on
//   confirm()      0 = nothing yet, != 0 = card detected
//   is_scanning()  a read is in flight
//   stop_scan()    the cleanup login runs when leaving its card wait
//
// Every address comes from the loader's recipes. Needs a loader exposing
// resolve_recipe and the aime recipes; without them, available() is false and
// the mod falls back to the segatools card key.

#pragma once

struct ModAPI;

namespace qr::card_reader {

// Checks that the recipes resolve. Does not touch the reader: the
// projSys::System singleton does not exist yet at ModOnLoad time.
bool init(const ModAPI* api);

bool available();

// Game thread, once per frame (from the projGame::Play tick slot).
void on_game_tick();

} // namespace qr::card_reader
