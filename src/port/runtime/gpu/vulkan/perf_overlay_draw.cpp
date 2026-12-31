#include "perf_overlay_draw.h"

#ifdef MW2_HAVE_VULKAN
#include "util.h"
#include "../../log.h"
#include "../../perf_overlay.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <mutex>
#include <vector>

namespace
{
#include "shaders/toast_shaders.inc"

    // At least the presenter's frames in flight.
    constexpr uint32_t kSlots = 4;
    // As perf_overlay.h's pixels are laid out.
    constexpr VkFormat kPictureFormat = VK_FORMAT_B8G8R8A8_UNORM;

    // shaders/toast.frag's push constants.
    struct Push
    {
        float place[4];
        float shown[4];
    };

    struct Target
    {
        VkImage image;
        VkImageView view;
        VkFramebuffer framebuffer;
    };

    // One frame in flight's copy of the box.
    struct Slot
    {
        VkImage picture = VK_NULL_HANDLE;
        VkDeviceMemory pictureMemory = VK_NULL_HANDLE;
        VkImageView pictureView = VK_NULL_HANDLE;
        VkBuffer staging = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        void* mapped = nullptr;
        uint32_t width = 0, height = 0;
        uint64_t version = 0;   // perf_overlay::Picture's
    };

    struct State
    {
        VkDevice device = VK_NULL_HANDLE;
        VkPhysicalDevice physical = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkSampler sampler = VK_NULL_HANDLE;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        VkDescriptorSet sets[kSlots]{};
        VkRenderPass pass = VK_NULL_HANDLE;
        std::vector<Target> targets;
        Slot slots[kSlots];
    };
    State g;
    // Record and ForgetTargets on the window's thread, Destroy on its way out.
    std::mutex g_lock;
    // A format the pipeline could not be made for, not tried again.
    VkFormat g_failed = VK_FORMAT_UNDEFINED;

    bool Check(VkResult result, const char* what)
    {
        if (result == VK_SUCCESS) return true;
        LOGW("vulkan: the frame rate box: %s failed (%d)", what, int(result));
        return false;
    }

    template <size_t N>
    VkShaderModule Module(const uint32_t (&words)[N])
    {
        VkShaderModuleCreateInfo info{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
        info.codeSize = sizeof words;
        info.pCode = words;
        VkShaderModule module = VK_NULL_HANDLE;
        Check(vkCreateShaderModule(g.device, &info, nullptr, &module), "a shader");
        return module;
    }

    // One colour attachment, the swapchain image, kept as it was: the
    // picture is blended over the frame already in it.
    bool MakePass()
    {
        VkAttachmentDescription attachment{};
        attachment.format = g.format;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkAttachmentReference colour{ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &colour;
        VkRenderPassCreateInfo info{ VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
        info.attachmentCount = 1;
        info.pAttachments = &attachment;
        info.subpassCount = 1;
        info.pSubpasses = &subpass;
        return Check(vkCreateRenderPass(g.device, &info, nullptr, &g.pass), "the render pass");
    }

    bool MakePipeline()
    {
        VkDescriptorSetLayoutBinding binding{};
        binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo setInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
        setInfo.bindingCount = 1;
        setInfo.pBindings = &binding;
        if (!Check(vkCreateDescriptorSetLayout(g.device, &setInfo, nullptr, &g.setLayout), "the set layout"))
            return false;

        VkPushConstantRange range{ VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push) };
        VkPipelineLayoutCreateInfo layoutInfo{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &g.setLayout;
        layoutInfo.pushConstantRangeCount = 1;
        layoutInfo.pPushConstantRanges = &range;
        if (!Check(vkCreatePipelineLayout(g.device, &layoutInfo, nullptr, &g.layout), "the pipeline layout"))
            return false;

        const VkShaderModule vertex = Module(kToastVertex), fragment = Module(kToastFragment);
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vertex;
        stages[0].pName = "main";
        stages[1] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fragment;
        stages[1].pName = "main";

        VkPipelineVertexInputStateCreateInfo input{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
        VkPipelineInputAssemblyStateCreateInfo assembly{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo multisample{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        // Over the frame by the picture's alpha; the window's alpha is left alone.
        VkPipelineColorBlendAttachmentState attachment{};
        attachment.blendEnable = VK_TRUE;
        attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        attachment.colorBlendOp = VK_BLEND_OP_ADD;
        attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment.alphaBlendOp = VK_BLEND_OP_ADD;
        attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
        VkPipelineColorBlendStateCreateInfo blend{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
        blend.attachmentCount = 1;
        blend.pAttachments = &attachment;
        const VkDynamicState dynamics[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
        VkPipelineDynamicStateCreateInfo dynamic{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = dynamics;

        VkGraphicsPipelineCreateInfo info{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
        info.renderPass = g.pass;
        info.subpass = 0;
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &input;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pColorBlendState = &blend;
        info.pDynamicState = &dynamic;
        info.layout = g.layout;
        const bool made = vertex && fragment &&
            Check(vkCreateGraphicsPipelines(g.device, VK_NULL_HANDLE, 1, &info, nullptr, &g.pipeline), "the pipeline");
        if (vertex) vkDestroyShaderModule(g.device, vertex, nullptr);
        if (fragment) vkDestroyShaderModule(g.device, fragment, nullptr);
        return made;
    }

    bool MakeDescriptors()
    {
        VkSamplerCreateInfo sampler{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (!Check(vkCreateSampler(g.device, &sampler, nullptr, &g.sampler), "the sampler")) return false;

        VkDescriptorPoolSize size{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kSlots };
        VkDescriptorPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
        poolInfo.maxSets = kSlots;
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &size;
        if (!Check(vkCreateDescriptorPool(g.device, &poolInfo, nullptr, &g.pool), "the descriptor pool")) return false;
        VkDescriptorSetLayout layouts[kSlots];
        std::fill(std::begin(layouts), std::end(layouts), g.setLayout);
        VkDescriptorSetAllocateInfo allocate{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        allocate.descriptorPool = g.pool;
        allocate.descriptorSetCount = kSlots;
        allocate.pSetLayouts = layouts;
        return Check(vkAllocateDescriptorSets(g.device, &allocate, g.sets), "the descriptor sets");
    }

    void DestroySlot(Slot& slot)
    {
        if (slot.pictureView) vkDestroyImageView(g.device, slot.pictureView, nullptr);
        if (slot.picture) vkDestroyImage(g.device, slot.picture, nullptr);
        if (slot.pictureMemory) vkFreeMemory(g.device, slot.pictureMemory, nullptr);
        if (slot.staging) vkDestroyBuffer(g.device, slot.staging, nullptr);
        if (slot.stagingMemory) vkFreeMemory(g.device, slot.stagingMemory, nullptr);
        slot = Slot{};
    }

    bool MakeSlot(Slot& slot, VkDescriptorSet set, uint32_t width, uint32_t height)
    {
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(g.physical, &memory);

        VkImageCreateInfo image{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = kPictureFormat;
        image.extent = { width, height, 1 };
        image.mipLevels = 1;
        image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (!Check(vkCreateImage(g.device, &image, nullptr, &slot.picture), "the picture")) return false;
        VkMemoryRequirements needs{};
        vkGetImageMemoryRequirements(g.device, slot.picture, &needs);
        VkMemoryAllocateInfo allocate{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
        allocate.allocationSize = needs.size;
        allocate.memoryTypeIndex = vk::util::FindMemory(memory, needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (allocate.memoryTypeIndex == UINT32_MAX ||
            !Check(vkAllocateMemory(g.device, &allocate, nullptr, &slot.pictureMemory), "the picture's memory") ||
            !Check(vkBindImageMemory(g.device, slot.picture, slot.pictureMemory, 0), "the picture's memory"))
            return false;
        VkImageViewCreateInfo view{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        view.image = slot.picture;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = kPictureFormat;
        view.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        if (!Check(vkCreateImageView(g.device, &view, nullptr, &slot.pictureView), "the picture's view")) return false;

        VkBufferCreateInfo buffer{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        buffer.size = VkDeviceSize(width) * height * 4;
        buffer.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (!Check(vkCreateBuffer(g.device, &buffer, nullptr, &slot.staging), "the picture's buffer")) return false;
        vkGetBufferMemoryRequirements(g.device, slot.staging, &needs);
        allocate.allocationSize = needs.size;
        allocate.memoryTypeIndex = vk::util::FindMemory(memory, needs.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (allocate.memoryTypeIndex == UINT32_MAX ||
            !Check(vkAllocateMemory(g.device, &allocate, nullptr, &slot.stagingMemory), "the picture's buffer") ||
            !Check(vkBindBufferMemory(g.device, slot.staging, slot.stagingMemory, 0), "the picture's buffer") ||
            !Check(vkMapMemory(g.device, slot.stagingMemory, 0, VK_WHOLE_SIZE, 0, &slot.mapped), "the picture's buffer"))
            return false;

        VkDescriptorImageInfo sampled{ g.sampler, slot.pictureView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        write.dstSet = set;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &sampled;
        vkUpdateDescriptorSets(g.device, 1, &write, 0, nullptr);
        slot.width = width;
        slot.height = height;
        return true;
    }

    // The slot's last commands are done, so its picture is free to replace.
    bool Upload(VkCommandBuffer commands, Slot& slot, VkDescriptorSet set, const perf_overlay::Picture& picture)
    {
        if (picture.width != slot.width || picture.height != slot.height)
        {
            DestroySlot(slot);
            if (!MakeSlot(slot, set, picture.width, picture.height))
            {
                DestroySlot(slot);
                return false;
            }
        }
        std::memcpy(slot.mapped, picture.pixels, size_t(picture.width) * picture.height * 4);
        vk::util::Barrier(commands, slot.picture, VK_IMAGE_ASPECT_COLOR_BIT,
                          VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          0, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        copy.imageExtent = { picture.width, picture.height, 1 };
        vkCmdCopyBufferToImage(commands, slot.staging, slot.picture, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        vk::util::Barrier(commands, slot.picture, VK_IMAGE_ASPECT_COLOR_BIT,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        slot.version = picture.version;
        return true;
    }

    void DestroyTargets()
    {
        for (const Target& target : g.targets)
        {
            vkDestroyFramebuffer(g.device, target.framebuffer, nullptr);
            vkDestroyImageView(g.device, target.view, nullptr);
        }
        g.targets.clear();
    }

    void DestroyAll()
    {
        if (!g.device) return;
        DestroyTargets();
        for (Slot& slot : g.slots) DestroySlot(slot);
        if (g.pool) vkDestroyDescriptorPool(g.device, g.pool, nullptr);
        if (g.sampler) vkDestroySampler(g.device, g.sampler, nullptr);
        if (g.pipeline) vkDestroyPipeline(g.device, g.pipeline, nullptr);
        if (g.layout) vkDestroyPipelineLayout(g.device, g.layout, nullptr);
        if (g.setLayout) vkDestroyDescriptorSetLayout(g.device, g.setLayout, nullptr);
        if (g.pass) vkDestroyRenderPass(g.device, g.pass, nullptr);
        g = State{};
    }

    bool Create(VkDevice device, VkPhysicalDevice physical, VkFormat format)
    {
        if (g.pipeline && g.format == format) return true;
        if (format == g_failed) return false;
        DestroyAll();
        g.device = device;
        g.physical = physical;
        g.format = format;
        if (!MakePass() || !MakePipeline() || !MakeDescriptors())
        {
            LOGW("vulkan: MW2_SHOW_FPS shows nothing: the box's pipeline could not be made");
            DestroyAll();
            g_failed = format;
            return false;
        }
        return true;
    }

    // The swapchain image's framebuffer, made the first time it is drawn into.
    VkFramebuffer TargetFramebuffer(VkImage image, VkExtent2D extent)
    {
        for (const Target& target : g.targets)
            if (target.image == image) return target.framebuffer;
        VkImageViewCreateInfo info{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        info.image = image;
        info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        info.format = g.format;
        info.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        VkImageView view = VK_NULL_HANDLE;
        if (!Check(vkCreateImageView(g.device, &info, nullptr, &view), "the window's view")) return VK_NULL_HANDLE;
        VkFramebufferCreateInfo framebufferInfo{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
        framebufferInfo.renderPass = g.pass;
        framebufferInfo.attachmentCount = 1;
        framebufferInfo.pAttachments = &view;
        framebufferInfo.width = extent.width;
        framebufferInfo.height = extent.height;
        framebufferInfo.layers = 1;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        if (!Check(vkCreateFramebuffer(g.device, &framebufferInfo, nullptr, &framebuffer), "the window's framebuffer"))
        {
            vkDestroyImageView(g.device, view, nullptr);
            return VK_NULL_HANDLE;
        }
        g.targets.push_back({ image, view, framebuffer });
        return framebuffer;
    }
}

void vk::perf_overlay_draw::Record(const Draw& draw)
{
    const perf_overlay::Picture picture = perf_overlay::Current(draw.extent.height);
    if (!picture.pixels || draw.slot >= kSlots || !draw.extent.width || !draw.extent.height) return;
    std::lock_guard lock(g_lock);
    if (!Create(draw.device, draw.physical, draw.targetFormat)) return;
    Slot& slot = g.slots[draw.slot];
    const VkDescriptorSet set = g.sets[draw.slot];
    if (slot.version != picture.version && !Upload(draw.commands, slot, set, picture)) return;
    const VkFramebuffer target = TargetFramebuffer(draw.target, draw.extent);
    if (!target) return;

    // A margin of a 36th of the height, clear of a TV's edge.
    const uint32_t margin = draw.extent.height / 36;
    if (margin >= draw.extent.width || margin >= draw.extent.height) return;
    const VkRect2D box{ { int32_t(margin), int32_t(margin) },
                        { std::min(picture.boxWidth, draw.extent.width - margin),
                          std::min(picture.boxHeight, draw.extent.height - margin) } };

    const VkCommandBuffer commands = draw.commands;
    vk::util::Barrier(commands, draw.target, VK_IMAGE_ASPECT_COLOR_BIT,
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                      VK_ACCESS_TRANSFER_WRITE_BIT,
                      VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);

    VkRenderPassBeginInfo begin{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    begin.renderPass = g.pass;
    begin.framebuffer = target;
    begin.renderArea = box;
    vkCmdBeginRenderPass(commands, &begin, VK_SUBPASS_CONTENTS_INLINE);

    const VkViewport viewport{ 0, 0, float(draw.extent.width), float(draw.extent.height), 0, 1 };
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, g.pipeline);
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &box);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, g.layout, 0, 1, &set, 0, nullptr);
    const float at = float(margin);
    const Push push{ { at, at, at + float(picture.width), at + float(picture.height) }, { 1.0f, 0, 0, 0 } };
    vkCmdPushConstants(commands, g.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, &push);
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRenderPass(commands);

    vk::util::Barrier(commands, draw.target, VK_IMAGE_ASPECT_COLOR_BIT,
                      VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
}

void vk::perf_overlay_draw::ForgetTargets()
{
    std::lock_guard lock(g_lock);
    if (g.device) DestroyTargets();
}

void vk::perf_overlay_draw::Destroy()
{
    std::lock_guard lock(g_lock);
    DestroyAll();
}
#endif
