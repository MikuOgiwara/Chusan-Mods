#pragma once

#include <chusan/modapi.h>

namespace ts::trace {

// Diagnostic (config trace_result=1): logs every state change of the result
// screen objects with the time spent in the previous state, to find which
// step is slow. Classes by RTTI, state machine layout from their tick.
void Install(const ModAPI* api);

}  // namespace ts::trace
