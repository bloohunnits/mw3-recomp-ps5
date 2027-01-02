#pragma once
// Vulkan for the maker. On the PS5 the driver is linked in and has one door, so its functions are asked for by name (Load); elsewhere they are the system's.
#if defined(MW3_PS5)
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>
#if defined(MW3_PS5)
#define MAKER_VK(X) X(vkDestroyDevice) X(vkDestroyInstance) X(vkAllocateCommandBuffers) X(vkAllocateDescriptorSets) X(vkAllocateMemory) X(vkBeginCommandBuffer) X(vkBindBufferMemory) X(vkCmdBindDescriptorSets) X(vkCmdBindPipeline) X(vkCmdCopyBuffer) X(vkCmdDispatch) X(vkCmdFillBuffer) X(vkCmdPipelineBarrier) X(vkCmdPushConstants) X(vkCreateBuffer) X(vkCreateCommandPool) X(vkCreateComputePipelines) X(vkCreateDescriptorPool) X(vkCreateDescriptorSetLayout) X(vkCreateDevice) X(vkCreateFence) X(vkCreatePipelineLayout) X(vkCreateShaderModule) X(vkDestroyBuffer) X(vkDestroyCommandPool) X(vkDestroyDescriptorPool) X(vkDestroyDescriptorSetLayout) X(vkDestroyFence) X(vkDestroyPipeline) X(vkDestroyPipelineLayout) X(vkDestroyShaderModule) X(vkEndCommandBuffer) X(vkEnumeratePhysicalDevices) X(vkFreeMemory) X(vkGetBufferMemoryRequirements) X(vkGetDeviceQueue) X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkMapMemory) X(vkQueueSubmit) X(vkResetCommandPool) X(vkResetFences) X(vkUpdateDescriptorSets) X(vkWaitForFences) X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp) X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkGetPhysicalDeviceProperties) X(vkGetQueryPoolResults)
namespace hd_maker
{
#define X(name) extern PFN_##name name;
    X(vkCreateInstance) MAKER_VK(X)
#undef X
    bool LoadFirst();                   // vkCreateInstance
    bool Load(VkInstance instance);     // and the others
}
#define X(name) using hd_maker::name;
X(vkCreateInstance) MAKER_VK(X)
#undef X
#endif
