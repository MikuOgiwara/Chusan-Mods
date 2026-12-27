#pragma once

#include <chusan/modapi.h>

namespace fb::trace {

// Diagnostic (config trace_boot=1): logs every state change of the boot
// sequence objects with the time spent in the previous state and the time
// since the process started. Classes by RTTI, layout from their tick.
void Install(const ModAPI* api);

}  // namespace fb::trace
