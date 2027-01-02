#pragma once
// The network that makes a texture four times as large, on the graphics chip: PBRify RPLKSRd V3 by Kim2091 (CC0) as compute shaders.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "vk.h"

namespace hd_maker
{
    class Net
    {
    public:
        static constexpr uint32_t kMargin = 16, kLargest = 288;
        // The device must have 16 bit floats in shaders and in storage buffers. `weights`: net.bin. Null when something could not be made.
        static std::unique_ptr<Net> Make(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family, const std::vector<uint8_t>& weights, std::string& why);
        ~Net();
        // `rgba`: w x h floats of four, the margin with them; w and h multiples of 4, at most kLargest. Answers (w - 32) * 4 x (h - 32) * 4
        // dots, 11:11:10 bits. Valid until the next Run.
        const uint32_t* Run(const float* rgba, uint32_t w, uint32_t h);
        // The same in two halves, so that the chip has its next work before it is done with this one: two can be on their way, answered in order.
        bool Start(const float* rgba, uint32_t w, uint32_t h);
        const uint32_t* Finish();          // valid until the next Start but one
        uint32_t Going() const;
        std::string Times(const float* rgba, uint32_t w, uint32_t h);       // what each step takes, for working on it
        // Blocks of the network in one piece of work for the chip; fewer leave it more often to others.
        uint32_t blocksAtOnce = 28;
        double seconds = 0;
    private:
        struct State; std::unique_ptr<State> s;
        Net();
    };
}
