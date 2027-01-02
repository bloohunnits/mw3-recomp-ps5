#include "vk.h"
#if defined(MW3_PS5)
extern "C" PFN_vkVoidFunction vk_icdGetInstanceProcAddr(VkInstance instance, const char* name);
namespace hd_maker
{
#define X(name) PFN_##name name = nullptr;
    X(vkCreateInstance) MAKER_VK(X)
#undef X
}
#define X(name) if (!(hd_maker::name = reinterpret_cast<PFN_##name>(vk_icdGetInstanceProcAddr(instance, #name)))) return false;
bool hd_maker::LoadFirst() { const VkInstance instance = VK_NULL_HANDLE; X(vkCreateInstance) return true; }
bool hd_maker::Load(VkInstance instance) { MAKER_VK(X) return true; }
#endif
