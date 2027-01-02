#include "hd_net.h"
#include "shaders.inc"
#include "wino_g.inc"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstring>

using namespace hd_maker;
namespace
{
    struct Push { uint32_t w, h, in, out, weights, bias, extra, gap; };
    constexpr uint32_t kX = 0, kM = 16, kY = 48, kRgb = 68, kSlices = 69;      // where each lies, in slices: M is used again for what follows it
    enum { kIn3, kMix1, kMix2, kAttention, kLast, kLarge, kRefine, kSum, kNorm, kSample, kTurn, kMul1, kMul2, kMul3, kBack1, kBack2, kBack3, kThere, kTimes, kHome, kShaders };
    struct Buffer { VkBuffer b = VK_NULL_HANDLE; VkDeviceMemory m = VK_NULL_HANDLE; void* at = nullptr; };
}
struct Net::State
{
    VkPhysicalDevice physical; VkDevice d; VkQueue q; uint32_t family;
    Buffer features, weights, sums, turned, made, products;
    // Two pieces of work: while the chip does one, the next is already waiting for it.
    struct Slot { Buffer in, out; VkDescriptorSet set = VK_NULL_HANDLE; VkCommandPool commands = VK_NULL_HANDLE; VkFence fence = VK_NULL_HANDLE; std::vector<VkCommandBuffer> c; uint32_t w = 0, h = 0, blocks = 0, used = 0; } slots[2];
    uint32_t first = 0, going = 0; std::chrono::steady_clock::time_point busy; VkQueryPool times = VK_NULL_HANDLE; double tick = 0; std::vector<uint32_t> timed;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE; VkPipelineLayout layout = VK_NULL_HANDLE; VkDescriptorPool pool = VK_NULL_HANDLE;
    VkPipeline p[kShaders]{};

    bool Make(Buffer& b, VkDeviceSize bytes, VkBufferUsageFlags use, bool host)
    {
        VkBufferCreateInfo i{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO }; i.size = bytes; i.usage = use | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        if (vkCreateBuffer(d, &i, nullptr, &b.b)) return false;
        VkMemoryRequirements r; vkGetBufferMemoryRequirements(d, b.b, &r); VkPhysicalDeviceMemoryProperties p; vkGetPhysicalDeviceMemoryProperties(physical, &p);
        // What the processor reads must be cached for it: reading the chip's own memory is many times slower.
        const VkMemoryPropertyFlags want[3] = { host ? VkMemoryPropertyFlags(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT) : VkMemoryPropertyFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT),
            host ? VkMemoryPropertyFlags(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) : 0u, 0u };
        for (uint32_t k = 0; k < (host ? 2u : 3u); k++)
            for (uint32_t t = 0; t < p.memoryTypeCount; t++)
                if (r.memoryTypeBits >> t & 1 && (p.memoryTypes[t].propertyFlags & want[k]) == want[k])
                {
                    VkMemoryAllocateInfo a{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; a.allocationSize = r.size; a.memoryTypeIndex = t;
                    if (vkAllocateMemory(d, &a, nullptr, &b.m)) { b.m = VK_NULL_HANDLE; continue; }
                    return !vkBindBufferMemory(d, b.b, b.m, 0) && (!host || !vkMapMemory(d, b.m, 0, VK_WHOLE_SIZE, 0, &b.at));
                }
        return false;
    }
    void Free(Buffer& b) { if (b.b) vkDestroyBuffer(d, b.b, nullptr); if (b.m) vkFreeMemory(d, b.m, nullptr); b = {}; }
    bool Send(Slot& o, uint32_t from, uint32_t n)
    {
        if (vkResetFences(d, 1, &o.fence)) return false;
        for (uint32_t i = 0; i < n; i++) { VkSubmitInfo s{ VK_STRUCTURE_TYPE_SUBMIT_INFO }; s.commandBufferCount = 1; s.pCommandBuffers = &o.c[from + i]; if (vkQueueSubmit(q, 1, &s, i + 1 == n ? o.fence : VK_NULL_HANDLE)) return false; }
        return true;
    }
    bool Wait(Slot& o) { return !vkWaitForFences(d, 1, &o.fence, VK_TRUE, 20000000000ull); }
    bool Pipeline(uint32_t n, const uint32_t* code, size_t bytes, uint32_t in = 0, uint32_t after = 0, bool constants = false, uint32_t x = 8, uint32_t y = 4)
    {
        VkShaderModuleCreateInfo m{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO }; m.codeSize = bytes; m.pCode = code; VkShaderModule module; if (vkCreateShaderModule(d, &m, nullptr, &module)) return false;
        const uint32_t values[4] = { in, after, x, y }; const VkSpecializationMapEntry e[4] = { { 0, 0, 4 }, { 1, 4, 4 }, { 2, 8, 4 }, { 3, 12, 4 } }; const VkSpecializationInfo special{ 4, e, 16, values };
        VkComputePipelineCreateInfo i{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO }; i.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        i.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; i.stage.module = module; i.stage.pName = "main"; i.stage.pSpecializationInfo = constants ? &special : nullptr; i.layout = layout;
        const VkResult r = vkCreateComputePipelines(d, VK_NULL_HANDLE, 1, &i, nullptr, &p[n]); vkDestroyShaderModule(d, module, nullptr); return !r;
    }
    bool Record(Slot& o, uint32_t W, uint32_t H, uint32_t blocksAtOnce)
    {
        if (W == o.w && H == o.h && o.blocks == blocksAtOnce) return true;
        auto& c = o.c; const uint32_t blocks = o.blocks = blocksAtOnce; o.w = W; o.h = H; vkResetCommandPool(d, o.commands, 0); if (times) timed.clear();
        const uint32_t n = (28 + blocks - 1) / blocks;
        if (c.size() < n) { const size_t had = c.size(); c.resize(n); VkCommandBufferAllocateInfo a{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO }; a.commandPool = o.commands; a.commandBufferCount = uint32_t(n - had); if (vkAllocateCommandBuffers(d, &a, &c[had])) return false; }
        const uint32_t slice = (W + 16) * (H + 16); VkCommandBuffer now = VK_NULL_HANDLE; uint32_t at = 0, used = 0, products_ = 0;
        const auto begin = [&] { now = c[used++]; VkCommandBufferBeginInfo b{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; vkBeginCommandBuffer(now, &b); vkCmdBindDescriptorSets(now, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &o.set, 0, nullptr);
            VkMemoryBarrier m{ VK_STRUCTURE_TYPE_MEMORY_BARRIER }; m.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT; m.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;       // after what was sent before
            vkCmdPipelineBarrier(now, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &m, 0, nullptr, 0, nullptr); };
        const auto wait = [&](VkPipelineStageFlags to, VkAccessFlags access) { VkMemoryBarrier m{ VK_STRUCTURE_TYPE_MEMORY_BARRIER }; m.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT; m.dstAccessMask = access;
            vkCmdPipelineBarrier(now, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, to, 0, 1, &m, 0, nullptr, 0, nullptr); };
        const auto stamp = [&](uint32_t which) { if (times && timed.size() < 1000) { vkCmdWriteTimestamp(now, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, times, uint32_t(timed.size())); timed.push_back(which); } };
        const auto run = [&](uint32_t which, Push u, uint32_t x, uint32_t y, uint32_t z) {
            u.w = W; u.h = H; vkCmdBindPipeline(now, VK_PIPELINE_BIND_POINT_COMPUTE, p[which]); vkCmdPushConstants(now, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof u, &u); vkCmdDispatch(now, x, y, z);
            wait(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT); stamp(which); };
        const uint32_t gx = (W / 4 + 7) / 8, gy = (H / 2 + 3) / 4;
        const auto conv = [&](uint32_t which, uint32_t from, uint32_t to, uint32_t in, uint32_t out, uint32_t taps, uint32_t extra = 0, uint32_t gap = 0) {
            const uint32_t size = in * out * taps * 4; if (which == kMix1 || which == kMix2 || which == kAttention)
            {
                const uint32_t tx = (W / 4 + 7) / 8, ty = (H / 4 + 7) / 8, n = which - kMix1;
                run(kTurn, { 0, 0, from * slice, in, 0, 0, 0, 0 }, tx, ty, in); run(kMul1 + n, { 0, 0, 0, 0, products_, 0, 0, 0 }, (W * H / 16 + 31) / 32, out / 8, 36);
                run(kBack1 + n, { 0, 0, from * slice, to * slice, 0, at + size, 0, gap }, tx, ty, out); products_ += in * out * 36 * 4; at += size + out; return;
            }
            run(which, { 0, 0, from * slice, to * slice, at, at + size, extra * slice, gap }, gx, gy, out); at += size + out; };
        begin(); if (times) vkCmdResetQueryPool(now, times, 0, 1000); vkCmdFillBuffer(now, features.b, 0, VkDeviceSize(slice) * kSlices * 8, 0);      // the borders
        wait(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        { std::vector<VkBufferCopy> rows(H); for (uint32_t y = 0; y < H; y++) rows[y] = { VkDeviceSize(y) * W * 8, (VkDeviceSize(kRgb) * slice + (y + 8) * (W + 16) + 8) * 8, VkDeviceSize(W) * 8 };
          vkCmdCopyBuffer(now, o.in.b, features.b, H, rows.data()); wait(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT); stamp(kShaders); }
        conv(kIn3, kRgb, kX, 1, 16, 9);
        for (uint32_t b = 0; b < 28; b++)
        {
            if (b && b % blocks == 0) { vkEndCommandBuffer(now); begin(); stamp(kShaders); }
            conv(kMix1, kX, kM, 16, 32, 9); conv(kMix2, kM, kY, 32, 16, 9, 0, 4); { const uint32_t n = ((W + 15) / 16) * ((H + 15) / 16); run(kThere, { 0, 0, kY * slice, 0, 0, 0, 0, 0 }, n, 4, 1); run(kTimes, { 0, 0, 0, 0, products_, 0, 0, 0 }, (n + 31) / 32, 1, 256);
              run(kHome, { 0, 0, 0, (kY + 4) * slice, 0, at + 4 * 1156 * 4, 0, 0 }, n, 4, 1); products_ += 1024 * 128; at += 4 * 1156 * 4 + 4; } conv(kAttention, kY + 4, kM, 16, 16, 9);
            run(kRefine, { 0, 0, kM * slice, (kM + 16) * slice, at, at + 1024, 0, 0 }, (W + 15) / 16, H, 4); at += 1024 + 16; run(kSum, {}, 4, 1, 1);
            run(kNorm, { 0, 0, (kM + 16) * slice, kX * slice, at, at + 16, kX * slice, 0 }, (W + 7) / 8, (H + 7) / 8, 16); at += 32;
        }
        conv(kLast, kX, kM, 16, 12, 9, kRgb); run(kSample, { 0, 0, kM * slice, 0, at, 0, kMargin, 0 }, (W - 2 * kMargin + 7) / 8, (H - 2 * kMargin + 7) / 8, 1);
        wait(VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT); vkEndCommandBuffer(now); o.used = used;
        return true;
    }
};
Net::Net() : s(new State{}) {}
Net::~Net()
{
    if (!s->d) return;
    while (s->going) Finish();
    for (Buffer* b : { &s->features, &s->weights, &s->sums, &s->turned, &s->made, &s->products, &s->slots[0].in, &s->slots[0].out, &s->slots[1].in, &s->slots[1].out }) s->Free(*b);
    for (VkPipeline p : s->p) vkDestroyPipeline(s->d, p, nullptr);
    vkDestroyPipelineLayout(s->d, s->layout, nullptr); vkDestroyDescriptorPool(s->d, s->pool, nullptr); vkDestroyDescriptorSetLayout(s->d, s->setLayout, nullptr);
    for (auto& o : s->slots) { vkDestroyCommandPool(s->d, o.commands, nullptr); vkDestroyFence(s->d, o.fence, nullptr); }
}
std::unique_ptr<Net> Net::Make(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family, const std::vector<uint8_t>& weights, std::string& why)
{
    std::unique_ptr<Net> n(new Net); State& s = *n->s; s.physical = physical; s.d = device; s.q = queue; s.family = family;
    const auto no = [&](const char* what) { why = what; return nullptr; };
    // The 3 x 3 layers' weights, turned (wino.py): of each of the 36, out slices, of each in slices, of each four columns of four.
    std::vector<_Float16> turned;
    {
        const _Float16* p = reinterpret_cast<const _Float16*>(weights.data()); size_t at = 1 * 16 * 36 + 16;     // after the first layer, in fours
        const auto layer = [&](uint32_t in, uint32_t out) {
            const size_t to = turned.size(); turned.resize(to + size_t(in) * out * 36 * 16);
            for (uint32_t o = 0; o < out; o++) for (uint32_t i = 0; i < in; i++) for (uint32_t c = 0; c < 16; c++)
            {
                double w[3][3], half[6][3]; for (uint32_t k = 0; k < 9; k++) w[k / 3][k % 3] = double(p[(at + (size_t(o) * in + i) * 36 + k * 4) * 4 + c]);
                for (uint32_t a = 0; a < 6; a++) for (uint32_t x = 0; x < 3; x++) half[a][x] = kG[a][0] * w[0][x] + kG[a][1] * w[1][x] + kG[a][2] * w[2][x];
                for (uint32_t a = 0; a < 6; a++) for (uint32_t b = 0; b < 6; b++) turned[to + ((size_t(a * 6 + b) * out + o) * in + i) * 16 + c] = _Float16(half[a][0] * kG[b][0] + half[a][1] * kG[b][1] + half[a][2] * kG[b][2]);
            }
            at += size_t(in) * out * 36 + out; };
        // The 17 x 17 layer's weights after Fourier (fft_mul.comp). Two real channels travel as one complex number z; what comes out is A z + B conj(z of the mirrored place).
        using Complex = std::complex<double>; Complex turn[32]; for (int i = 0; i < 32; i++) turn[i] = std::polar(1., 2 * 3.14159265358979323846 * i / 32);      // the other way round: the layer does not mirror its weights
        const auto large = [&] {
            const size_t to = turned.size(); turned.resize(to + 1024 * 128 * 4); std::vector<Complex> k(size_t(256) * 1024);
            for (uint32_t r = 0; r < 16; r++) for (uint32_t c = 0; c < 16; c++)
            {
                Complex half[17][32]; for (uint32_t y = 0; y < 17; y++) for (uint32_t u = 0; u < 32; u++) { Complex sum = 0; for (uint32_t x = 0; x < 17; x++) sum += double(p[(at + (((r / 4) * 4 + c / 4) * 289 + y * 17 + x) * 4 + c % 4) * 4 + r % 4]) * turn[x * u % 32]; half[y][u] = sum; }
                for (uint32_t v = 0; v < 32; v++) for (uint32_t u = 0; u < 32; u++) { Complex sum = 0; for (uint32_t y = 0; y < 17; y++) sum += half[y][u] * turn[y * v % 32]; k[(size_t(r) * 16 + c) * 1024 + v * 32 + u] = sum / 32.; }
            }
            const Complex i(0, 1);
            for (uint32_t f = 0; f < 1024; f++) for (uint32_t b = 0; b < 8; b++) for (uint32_t a = 0; a < 8; a++)
            {
                const auto h = [&](uint32_t r, uint32_t c) { return k[(size_t(r) * 16 + c) * 1024 + f]; }; const Complex m = h(2 * b, 2 * a) + i * h(2 * b + 1, 2 * a), n = h(2 * b, 2 * a + 1) + i * h(2 * b + 1, 2 * a + 1), A = (m - i * n) / 2., B = (m + i * n) / 2.;
                _Float16* g = &turned[to + ((size_t(f) * 4 + b / 2) * 32 + a / 2 * 8) * 4]; const uint32_t row = b % 2 * 2, column = a % 2 * 2;
                const auto put = [&](uint32_t c, uint32_t r, double v) { g[c * 4 + r] = _Float16(v); };
                put(column, row, A.real()); put(column, row + 1, A.imag()); put(column + 1, row, -A.imag()); put(column + 1, row + 1, A.real());
                put(4 + column, row, B.real()); put(4 + column, row + 1, B.imag()); put(4 + column + 1, row, B.imag()); put(4 + column + 1, row + 1, -B.real());
            }
            at += 4 * 4 * 1156 + 4; };
        for (uint32_t b = 0; b < 28; b++) { layer(16, 32); layer(32, 16); large(); layer(16, 16); at += 1024 + 16 + 32; }
    }
    constexpr VkDeviceSize side = kLargest + 16, dots = kLargest * kLargest, big = (kLargest - 2 * kMargin) * 4;
    if (!s.Make(s.features, side * side * kSlices * 8, VK_BUFFER_USAGE_TRANSFER_DST_BIT, false) || !s.Make(s.weights, weights.size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT, false) ||
        !s.Make(s.sums, (4 + 4 * dots / 16 + 64) * 16, 0, false) || !s.Make(s.slots[0].in, dots * 8, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true) || !s.Make(s.slots[1].in, dots * 8, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true) || !s.Make(s.slots[0].out, big * big * 4, 0, true) || !s.Make(s.slots[1].out, big * big * 4, 0, true) ||
        !s.Make(s.turned, dots / 16 * 36 * 32 * 8, 0, false) || !s.Make(s.made, dots / 16 * 36 * 32 * 8, 0, false) || !s.Make(s.products, turned.size() * 2, VK_BUFFER_USAGE_TRANSFER_DST_BIT, false)) return no("no memory");
    VkDescriptorSetLayoutBinding b[7]{}; for (uint32_t i = 0; i < 7; i++) b[i] = { i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
    VkDescriptorSetLayoutCreateInfo l{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO }; l.bindingCount = 7; l.pBindings = b; if (vkCreateDescriptorSetLayout(device, &l, nullptr, &s.setLayout)) return no("set layout");
    const VkPushConstantRange range{ VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push) }; VkPipelineLayoutCreateInfo pl{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO }; pl.setLayoutCount = 1; pl.pSetLayouts = &s.setLayout; pl.pushConstantRangeCount = 1; pl.pPushConstantRanges = &range;
    if (vkCreatePipelineLayout(device, &pl, nullptr, &s.layout)) return no("layout");
    const VkDescriptorPoolSize size{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 14 }; VkDescriptorPoolCreateInfo po{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO }; po.maxSets = 2; po.poolSizeCount = 1; po.pPoolSizes = &size;
    VkDescriptorSetAllocateInfo sa{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO }; sa.descriptorSetCount = 1; sa.pSetLayouts = &s.setLayout;
    if (vkCreateDescriptorPool(device, &po, nullptr, &s.pool) || (sa.descriptorPool = s.pool, vkAllocateDescriptorSets(device, &sa, &s.slots[0].set)) || vkAllocateDescriptorSets(device, &sa, &s.slots[1].set)) return no("descriptors");
    for (auto& o : s.slots)
    {
    const VkBuffer bound[7] = { s.features.b, s.weights.b, s.sums.b, o.out.b, s.turned.b, s.made.b, s.products.b }; VkDescriptorBufferInfo info[7]; VkWriteDescriptorSet w[7];
    for (uint32_t i = 0; i < 7; i++) { info[i] = { bound[i], 0, VK_WHOLE_SIZE }; w[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, o.set, i, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &info[i], nullptr }; }
    vkUpdateDescriptorSets(device, 7, w, 0, nullptr);
    }
    if (!s.Pipeline(kIn3, conv3_spv, sizeof conv3_spv, 1, 0, true) ||
        !s.Pipeline(kTurn, wino_in_spv, sizeof wino_in_spv) || 
        !s.Pipeline(kBack1, wino_out_spv, sizeof wino_out_spv, 32, 1, true, 8, 8) || !s.Pipeline(kBack2, wino_out_spv, sizeof wino_out_spv, 16, 0, true, 8, 8) ||
        !s.Pipeline(kBack3, wino_out_spv, sizeof wino_out_spv, 16, 2, true, 8, 8) || !s.Pipeline(kMul1, wino_share_spv, sizeof wino_share_spv, 16, 32, true) || !s.Pipeline(kMul2, wino_share_spv, sizeof wino_share_spv, 32, 16, true) || !s.Pipeline(kMul3, wino_share_spv, sizeof wino_share_spv, 16, 16, true) || 
        !s.Pipeline(kLast, conv3_spv, sizeof conv3_spv, 16, 3, true) || !s.Pipeline(kThere, fft_in_spv, sizeof fft_in_spv) || !s.Pipeline(kTimes, fft_mul_spv, sizeof fft_mul_spv) || !s.Pipeline(kHome, fft_out_spv, sizeof fft_out_spv) ||
        !s.Pipeline(kRefine, refine_spv, sizeof refine_spv) || !s.Pipeline(kSum, sum_spv, sizeof sum_spv) || !s.Pipeline(kNorm, norm_spv, sizeof norm_spv) || !s.Pipeline(kSample, sample_spv, sizeof sample_spv)) return no("a shader was refused");
    VkCommandPoolCreateInfo cp{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }; cp.queueFamilyIndex = family; VkFenceCreateInfo f{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    for (auto& o : s.slots) if (vkCreateCommandPool(device, &cp, nullptr, &o.commands) || vkCreateFence(device, &f, nullptr, &o.fence)) return no("commands");
    auto& o = s.slots[0]; VkCommandBufferAllocateInfo a{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO }; a.commandPool = o.commands; a.commandBufferCount = 1; o.c.resize(1); if (vkAllocateCommandBuffers(device, &a, o.c.data())) return no("commands");
    const auto fill = [&](Buffer& to, const void* from, size_t bytes) {       // through the small one, a piece at a time
        constexpr size_t most = size_t(dots) * 8;
        for (size_t at = 0; at < bytes; at += most)
        {
            const size_t now = std::min(most, bytes - at); std::memcpy(o.in.at, static_cast<const char*>(from) + at, now); VkCommandBufferBeginInfo begin{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; vkResetCommandPool(device, o.commands, 0); vkBeginCommandBuffer(o.c[0], &begin);
            const VkBufferCopy copy{ 0, at, now }; vkCmdCopyBuffer(o.c[0], o.in.b, to.b, 1, &copy); vkEndCommandBuffer(o.c[0]); if (!s.Send(o, 0, 1) || !s.Wait(o)) return false;
        }
        return true; };
    if (!fill(s.weights, weights.data(), weights.size()) || !fill(s.products, turned.data(), turned.size() * 2)) return no("the weights");
    return n;
}
bool Net::Start(const float* rgba, uint32_t w, uint32_t h)
{
    State::Slot& o = s->slots[(s->first + s->going) % 2];
    if (s->going == 2 || w % 4 || h % 4 || w > kLargest || h > kLargest || w <= 2 * kMargin || h <= 2 * kMargin || !s->Record(o, w, h, blocksAtOnce)) return false;
    _Float16* to = static_cast<_Float16*>(o.in.at); for (size_t i = 0; i < size_t(w) * h * 4; i++) to[i] = _Float16(rgba[i]);
    if (!s->Send(o, 0, o.used)) return false;
    if (!s->going++) s->busy = std::chrono::steady_clock::now();
    return true;
}
uint32_t Net::Going() const { return s->going; }
const uint32_t* Net::Finish()
{
    if (!s->going) return nullptr;
    State::Slot& o = s->slots[s->first]; s->first ^= 1; s->going--; const bool ok = s->Wait(o);
    const auto now = std::chrono::steady_clock::now(); seconds += std::chrono::duration<double>(now - s->busy).count(); s->busy = now;
    return ok ? static_cast<const uint32_t*>(o.out.at) : nullptr;
}
const uint32_t* Net::Run(const float* rgba, uint32_t w, uint32_t h) { return Start(rgba, w, h) ? Finish() : nullptr; }
std::string Net::Times(const float* rgba, uint32_t w, uint32_t h)
{
    static const char* const names[] = { "first", "mix1", "mix2", "attention", "last", "17x17", "1x1", "sum", "norm", "sample", "turn", "times1", "times2", "times3", "back1", "back2", "back3", "fourier", "fourier times", "fourier back" };
    while (s->going) Finish();
    VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(s->physical, &pr); VkQueryPoolCreateInfo i{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO }; i.queryType = VK_QUERY_TYPE_TIMESTAMP; i.queryCount = 1000; if (vkCreateQueryPool(s->d, &i, nullptr, &s->times)) return "no times";
    for (auto& o : s->slots) o.w = 0;
    std::string r; if (Run(rgba, w, h))
    {
        std::vector<uint64_t> t(s->timed.size()); double of[kShaders]{}; char line[64];
        if (!vkGetQueryPoolResults(s->d, s->times, 0, uint32_t(t.size()), t.size() * 8, t.data(), 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT))
        { for (size_t k = 1; k < t.size(); k++) if (s->timed[k] < kShaders) of[s->timed[k]] += double(t[k] - t[k - 1]) * pr.limits.timestampPeriod / 1e6; snprintf(line, sizeof line, "%.1f ms:", double(t.back() - t[0]) * pr.limits.timestampPeriod / 1e6); r = line; for (int k = 0; k < kShaders; k++) if (of[k] > 0) { snprintf(line, sizeof line, " %s %.1f", names[k], of[k]); r += line; } }
    }
    vkDestroyQueryPool(s->d, s->times, nullptr); s->times = VK_NULL_HANDLE; for (auto& o : s->slots) o.w = 0;
    return r;
}
