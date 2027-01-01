#pragma once

#include <lug/Graphics/Vulkan/API/Buffer.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/ImageView.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetAllocator.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

class Renderer;

namespace Render {

// One upload. Storage views and descriptor sets must outlive its submission.
class Mipmaps {
public:
    // TRANSFER_SRC also allows independent readback of each generated level.
    static constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT |
                                               VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

    bool prepare(Renderer& renderer, VkFormat format, uint32_t width, uint32_t height);
    VkImageCreateFlags flags() const { return _srgb ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0; }
    uint32_t levels() const { return _levels; }
    bool record(Renderer& renderer, const API::Image& image, const API::CommandBuffer& commands,
                bool alphaWeighted, float cutoff, uint32_t repeatMask);

private:
    bool preserveCoverage(Renderer& renderer, VkExtent2D size, const API::CommandBuffer& commands,
                          float cutoff, uint32_t repeatMask);

    API::DeviceMemory _memory;
    API::Buffer _search;
    uint32_t _levels{1};
    bool _srgb{false};
    std::vector<API::ImageView> _views;
    std::vector<DescriptorSetAllocator::Allocation> _sets;
};

} // Render
} // Vulkan
} // Graphics
} // lug
