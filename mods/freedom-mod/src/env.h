#pragma once

#include <chusan/modapi.h>

namespace fm {

extern const ModAPI* api;
constexpr const char* kModName = "freedom_mod";

void Log(const char* fmt, ...);

} // namespace fm
