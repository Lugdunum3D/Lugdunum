#pragma once

#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace {

// Count the application's Vulkan calls only while a pass replaces its attachments.
class AllocationProbe {
public:
    AllocationProbe() {
        active = this;
        vkCreateImage = create;
        vkDestroyImage = destroy;
        vkAllocateMemory = allocate;
        vkFreeMemory = release;
    }
    AllocationProbe(const AllocationProbe&) = delete;
    AllocationProbe& operator=(const AllocationProbe&) = delete;

    ~AllocationProbe() {
        vkCreateImage = originalCreate;
        vkDestroyImage = originalDestroy;
        vkAllocateMemory = originalAllocate;
        vkFreeMemory = originalRelease;
        active = nullptr;
    }

    size_t created{}, destroyed{}, allocated{}, freed{};
    VkDeviceSize bytes{};
    bool overlap{};

private:
    static VKAPI_ATTR VkResult VKAPI_CALL create(VkDevice device, const VkImageCreateInfo* info,
                                                const VkAllocationCallbacks* callbacks, VkImage* image) {
        ++active->created;
        return active->originalCreate(device, info, callbacks, image);
    }
    static VKAPI_ATTR void VKAPI_CALL destroy(VkDevice device, VkImage image, const VkAllocationCallbacks* callbacks) {
        active->overlap |= active->created != 0;
        ++active->destroyed;
        active->originalDestroy(device, image, callbacks);
    }
    static VKAPI_ATTR VkResult VKAPI_CALL allocate(VkDevice device, const VkMemoryAllocateInfo* info,
                                                  const VkAllocationCallbacks* callbacks, VkDeviceMemory* memory) {
        ++active->allocated;
        active->bytes += info->allocationSize;
        return active->originalAllocate(device, info, callbacks, memory);
    }
    static VKAPI_ATTR void VKAPI_CALL release(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks* callbacks) {
        active->overlap |= active->created != 0 || active->allocated != 0;
        ++active->freed;
        active->originalRelease(device, memory, callbacks);
    }

    static AllocationProbe* active;
    const PFN_vkCreateImage originalCreate{vkCreateImage};
    const PFN_vkDestroyImage originalDestroy{vkDestroyImage};
    const PFN_vkAllocateMemory originalAllocate{vkAllocateMemory};
    const PFN_vkFreeMemory originalRelease{vkFreeMemory};
};
AllocationProbe* AllocationProbe::active = nullptr;

} // namespace
