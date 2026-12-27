#include "log.h"

#include <chusan/modapi.h>

#include <windows.h>

#include <cstdarg>
#include <cstdio>

namespace qr {

const char* const kModName = "quick_retry";

static const ModAPI* g_api = nullptr;
static ULONGLONG g_load_ms = 0;

void log_init(const ModAPI* api) {
    g_api = api;
    g_load_ms = GetTickCount64();
}

void logf(const char* fmt, ...) {
    if (!g_api || !g_api->log) return;

    // Milliseconds since load, so a stalled state machine can be told apart
    // from one that was simply interrupted by the next key press.
    char msg[512];
    const int prefix = std::snprintf(msg, sizeof(msg), "[+%llums] ",
                                     GetTickCount64() - g_load_ms);
    if (prefix < 0 || static_cast<size_t>(prefix) >= sizeof(msg)) return;

    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg + prefix, sizeof(msg) - prefix, fmt, args);
    va_end(args);

    g_api->log(kModName, msg);
}

} // namespace qr
