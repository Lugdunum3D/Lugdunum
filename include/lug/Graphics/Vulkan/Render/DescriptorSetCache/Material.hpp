#pragma once

#include <lug/Graphics/Vulkan/Render/BufferPool/SubBuffer.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/DescriptorSetCache.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

class LUG_GRAPHICS_API Material : public DescriptorSetCache {
public:
    Material(Renderer& renderer);

    Material(const Material&) = delete;
    Material(Material&&) = delete;

    Material& operator=(const Material&) = delete;
    Material& operator=(Material&&) = delete;

    ~Material() = default;

    const DescriptorSet* allocate(const BufferPool::SubBuffer& subBuffer);
};

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
