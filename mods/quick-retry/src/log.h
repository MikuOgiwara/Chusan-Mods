// Logging helper: one prefix, small stack buffers.
//
// Callbacks run on game threads and the loader documents a ~1 MB stack
// budget, so every buffer here is fixed and small - never format into a
// large local.

#pragma once

struct ModAPI;

namespace qr {

extern const char* const kModName;

void log_init(const ModAPI* api);

// Formats into a 512-byte stack buffer and forwards to ModAPI::log.
void logf(const char* fmt, ...);

} // namespace qr
