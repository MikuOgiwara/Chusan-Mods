// What asks for a retry.
//
// Two sources, both edge-triggered (holding fires once):
//   - the retry key (key1, F5 by default) - a plain keyboard shortcut
//   - the card: under segatools' keyboard emulation "a card is on the reader"
//     is a key held down ([aime] scan, Enter by default), read from
//     segatools.ini the way segatools itself reads it
//
// On a real reader or a real cabinet there is no such key; seeing the card
// there means reading what the game itself sees - see aime_probe.h.

#pragma once

namespace qr::trigger {

// Resolves the card key. Call once, after the config is loaded.
void init();

// Render thread, once per frame.
void poll();

// The key standing for "card on reader", 0 when there is none.
int card_vk();

// What a card presented right now asks for: quick death / song select when
// exactly the death / select cells are held on the slider, card_action otherwise.
int card_strategy();

} // namespace qr::trigger
