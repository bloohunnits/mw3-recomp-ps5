#pragma once
// HD textures, made on the player's own machine from their own disc: every texture Survival loads is read from the level files, made two or
// four times as large by the network (hd_net.h), held to the original (made small again it is the original), and kept in two files:
//   hd_made.bin   the pictures' blocks, one after the other, each from a multiple of 4096
//   hd_made.idx   records of 40 bytes (gpu::hd::Picture), added after what they name: the spare word says which kind
// Stopped at any moment, it goes on where it was, and what there is can be used already (runtime/gpu/hd_pack.cpp).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace hd_maker
{
    class Net;
    struct Disc
    {
        std::function<uint64_t(const std::string& name)> size;     // 0 when it is not there
        std::function<bool(const std::string& name, uint64_t at, uint64_t bytes, std::vector<uint8_t>& to)> read;
    };
    struct Spent { double chip = 0, copy = 0, start = 0, idle = 0, pack = 0; uint32_t tiles = 0; }; extern Spent spent;      // seconds the feeding thread waits for the chip, copies, sends, has nothing to send; and of all the packing threads
    struct Progress { const char* where; double part; uint32_t made; uint64_t bytes; };
    // About what the whole takes on the drive.
    constexpr uint64_t kBytes = 5000000000ull;
    // `go` is asked and told a few times a second; false stops. Empty when all is made, "stopped", or a sentence for the player.
    std::string Make(const Disc& disc, const std::string& folder, Net& net, int threads, const std::function<bool(const Progress&)>& go);
    bool Whole(const std::string& folder);
}
