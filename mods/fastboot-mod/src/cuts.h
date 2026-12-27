#pragma once

#include <chusan/modapi.h>

namespace fb::cuts {

// Applies every boot wait cut whose config key is on (sites.h). Each one is
// found by signature, checked, then written with the SDK's verified
// apply_patch. Returns how many were applied; the log says why one was not.
int Apply(const ModAPI* api);

}  // namespace fb::cuts
