// What segatools does with the card reader on this install, read the same way
// segatools itself reads it (common/util/env.c, common/aimeio/aimeio.c).
//
// Under segatools' built-in reader emulation, "a card is on the reader" is a
// key held down - [aime] scan, Enter by default. That key only exists when
// emulation is on AND no custom aimeio DLL has taken over the reader. On a real
// cabinet there is no segatools at all, so nothing is found and the caller
// must rely on another way to see the card.

#pragma once

namespace qr::segatools {

struct CardKey {
    bool ini_found;
    bool emulated;       // [aime] enable=1 and no custom aimeio DLL
    int vk;              // the key that stands for "card on reader", 0 if none
    const char* reason;  // why there is or isn't a key, for the log
};

CardKey find_card_key();

} // namespace qr::segatools
