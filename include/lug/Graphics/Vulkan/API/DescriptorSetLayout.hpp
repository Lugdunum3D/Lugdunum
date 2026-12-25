#pragma once

#include <map>
#include <memory>

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace API {

namespace Builder {
class DescriptorSetLayout;
} // Builder

class Device;

class LUG_GRAPHICS_API DescriptorSetLayout {
    friend class Builder::DescriptorSetLayout;

public:
    using DescriptorCounts = std::map<VkDescriptorType, uint32_t>;

    DescriptorSetLayout() = default;

    DescriptorSetLayout(const DescriptorSetLayout&) = delete;
    DescriptorSetLayout(DescriptorSetLayout&& descriptorSetLayout);

    DescriptorSetLayout& operator=(const DescriptorSetLayout&) = delete;
    DescriptorSetLayout& operator=(DescriptorSetLayout&& descriptorSetLayout);

    ~DescriptorSetLayout();

    explicit operator VkDescriptorSetLayout() const {
        return _descriptorSetLayout;
    }

    /**
     * @brief      Gets the device associated with this DescriptorSetLayout.
     *
     * @return     The device.
     */
    const Device* getDevice() const;

    /// Number of descriptors of each type required to allocate one set.
    const DescriptorCounts& getDescriptorCounts() const;

    void destroy();

private:
    explicit DescriptorSetLayout(VkDescriptorSetLayout descriptorSetLayout, const Device* device, DescriptorCounts descriptorCounts);

private:
    VkDescriptorSetLayout _descriptorSetLayout{VK_NULL_HANDLE};
    const Device* _device{nullptr};
    DescriptorCounts _descriptorCounts;
};

#include <lug/Graphics/Vulkan/API/DescriptorSetLayout.inl>

} // API
} // Vulkan
} // Graphics
} // lug
