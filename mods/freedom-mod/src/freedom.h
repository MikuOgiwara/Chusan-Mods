#pragma once

namespace fm::freedom {

// Both patches or none. Returns false (nothing written) if a signature is
// missing, ambiguous, or the original bytes are not the expected ones.
bool Apply(int tracks);
void Restore();

} // namespace fm::freedom
