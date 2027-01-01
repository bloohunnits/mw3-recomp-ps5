#pragma once
#include <atomic>
#include <cstdint>

// Recordings started and ended while the game runs (console.cpp's "live" lines), in place of what the run began with (MW2_DUMP_FRAMES,
// MW2_AUDIO_DUMP). Null: as the run began; empty: none.
namespace diag::live
{
    inline std::atomic<const char*> frames{ nullptr }, sound{ nullptr };
    inline std::atomic<uint32_t> every{ 1 };
}
