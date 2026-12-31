#pragma once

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
    enum class Method { None, Compute, Blit };

    Method select(Renderer& renderer, VkFormat format, uint32_t width, uint32_t height);
    uint32_t levels() const { return _levels; }
    bool record(Renderer& renderer, const API::Image& image, const API::CommandBuffer& commands);

private:
    Method _method{Method::None};
    uint32_t _levels{1};
    bool _srgb{false};
    std::vector<API::ImageView> _views;
    std::vector<DescriptorSetAllocator::Allocation> _sets;
};

} // Render
} // Vulkan
} // Graphics
} // lug
