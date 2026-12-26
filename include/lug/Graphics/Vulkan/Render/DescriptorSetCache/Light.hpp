#pragma once

#include <lug/Graphics/Vulkan/Render/BufferPool/SubBuffer.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/DescriptorSetCache.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

class LUG_GRAPHICS_API Light : public DescriptorSetCache {
public:
    Light(Renderer& renderer);

    Light(const Light&) = delete;
    Light(Light&&) = delete;

    Light& operator=(const Light&) = delete;
    Light& operator=(Light&&) = delete;

    ~Light() = default;

    const DescriptorSet* allocate(const BufferPool::SubBuffer& lights, const BufferPool::SubBuffer& shadows,
                                  const VkDescriptorImageInfo& depth);
};

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
