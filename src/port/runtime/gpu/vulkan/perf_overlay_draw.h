#pragma once
// MW2_SHOW_FPS's box (perf_overlay.h) over the window's top left corner. The
// popup's way (toast_draw.h) with its shaders, but state of its own, so both
// can be up together; a picture for each frame in flight, so a new text waits
// for nothing.
#ifdef MW2_HAVE_VULKAN
#include <cstdint>
#include <vulkan/vulkan.h>

namespace vk::perf_overlay_draw
{
    struct Draw
    {
        VkDevice device;
        VkPhysicalDevice physical;
        VkCommandBuffer commands;
        uint32_t slot;                // the presenter's frame in flight, its fence waited for
        VkImage target;               // TRANSFER_DST, and left so
        VkFormat targetFormat;
        VkExtent2D extent;
    };
    // Nothing is recorded before there is a text, or where the pipeline could
    // not be made.
    void Record(const Draw& draw);

    // The views of the swapchain's images, before it is replaced.
    void ForgetTargets();
    void Destroy();
}
#endif
