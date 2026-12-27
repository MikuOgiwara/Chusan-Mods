#pragma once

namespace fm::trigger {

// Card presented to the reader at song select (scanned only there, so it
// never competes with quick_retry, which scans during a track), or the
// `end_key` key (F7 by default) while the game window has the focus. Both
// call credit::RequestExit().
bool Install();

} // namespace fm::trigger
