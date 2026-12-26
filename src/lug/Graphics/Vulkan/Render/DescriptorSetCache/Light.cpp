#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/Light.hpp>

#include <lug/Graphics/Vulkan/API/Buffer.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

Light::Light(Renderer& renderer) : DescriptorSetCache(renderer) {}

const DescriptorSet* Light::allocate(const BufferPool::SubBuffer& lights, const BufferPool::SubBuffer& shadows,
                                     const VkDescriptorImageInfo& depth) {
    return allocateBuffersAndImage(
        _renderer.getPipeline(Pipeline::getModelBaseId())->getPipelineAPI().getLayout()->getDescriptorSetLayouts()[1],
        {{static_cast<VkBuffer>(*lights.getBuffer()), 0, lights.getSize()},
         {static_cast<VkBuffer>(*shadows.getBuffer()), 0, shadows.getSize()}}, depth
    );
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
