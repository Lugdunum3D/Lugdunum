#include <lug/Graphics/Vulkan/API/DescriptorSetLayout.hpp>

#include <utility>

#include <lug/Graphics/Vulkan/API/Device.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace API {

DescriptorSetLayout::DescriptorSetLayout(VkDescriptorSetLayout descriptorSetLayout, const Device* device, DescriptorCounts descriptorCounts) :
    _descriptorSetLayout(descriptorSetLayout),
    _device(device),
    _descriptorCounts(std::move(descriptorCounts)) {}

DescriptorSetLayout::DescriptorSetLayout(DescriptorSetLayout&& descriptorSetLayout) {
    *this = std::move(descriptorSetLayout);
}

DescriptorSetLayout& DescriptorSetLayout::operator=(DescriptorSetLayout&& descriptorSetLayout) {
    if (this == &descriptorSetLayout) {
        return *this;
    }

    destroy();

    _descriptorSetLayout = std::exchange(descriptorSetLayout._descriptorSetLayout, VK_NULL_HANDLE);
    _device = std::exchange(descriptorSetLayout._device, nullptr);
    _descriptorCounts.swap(descriptorSetLayout._descriptorCounts);

    return *this;
}

DescriptorSetLayout::~DescriptorSetLayout() {
    destroy();
}

void DescriptorSetLayout::destroy() {
    if (_descriptorSetLayout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(static_cast<VkDevice>(*_device), _descriptorSetLayout, nullptr);
        _descriptorSetLayout = VK_NULL_HANDLE;
    }
    _device = nullptr;
    _descriptorCounts.clear();
}

} // API
} // Vulkan
} // Graphics
} // lug
