#pragma once
#include <cstdint>

// This port's release, 0.7.5 as 705. Two players of different releases are not let in together (online/direct.cpp): a match runs on both
// consoles from the same rules. tools/release.py checks it against the version being packed. Releases up to 0.7.4 all count as 0.
constexpr uint32_t kPortRelease = 705;
