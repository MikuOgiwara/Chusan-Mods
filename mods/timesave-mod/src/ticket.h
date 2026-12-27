#pragma once

#include <chusan/modapi.h>

namespace ts::ticket {

// Ticket select screen: pick `ticket` automatically (a ticket id from
// data\A000\ticket\*\Ticket.xml) as soon as the list is shown, through the
// game's own decide logic, confirm dialogs skipped. 0 = no ticket. A ticket
// not offered on this play = no ticket. Returns false when not installed.
bool Install(const ModAPI* api, int ticket);

}  // namespace ts::ticket
