// Probe: what does the game do with the card reader during a song?
//
// On a real reader or a real cabinet there is no key standing for the card:
// segatools is absent, or a DLL talks to the reader directly, and amdaemon.exe
// (a separate 64-bit process) relays "card present" to the game over IPC. The
// game's side of that link is amdaemon::ctrl::AimeCtrl, resolved here by RTTI
// name like everything else in this mod.
//
// This probe hooks AimeCtrl's virtual slots and logs, once per second, how
// often each one runs - plus the caller and the first stack arguments on the
// first hits, and again right after the card key goes down. One run answers
// the question that decides everything: does the game still talk to the reader
// during a song, and does anything change when a card is presented?
//
// Observation only: nothing here ever calls into the game. Off unless
// aime_probe=1.

#pragma once

struct ModAPI;

namespace qr::aime_probe {

bool init(const ModAPI* api);

// Render thread, once per frame: rate summary and card-key correlation.
void on_frame();

// The amdaemon::ctrl::AimeCtrl instance seen by the hooks (vtable-checked),
// nullptr until the first call or when the probe is off.
void* aime_ctrl_instance();

} // namespace qr::aime_probe
