#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/Light.hpp>

#include <lug/Graphics/Vulkan/API/Buffer.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

Light::Light(Renderer& renderer) : DescriptorSetCache(renderer) {}

const DescriptorSet* Light::allocate(VkDescriptorBufferInfo lights, const BufferPool::SubBuffer& shadows,
                                     const VkDescriptorImageInfo& depth) {
    return allocateStorageAndUniform(
        _renderer.getPipeline(Pipeline::getModelBaseId())->getPipelineAPI().getLayout()->getDescriptorSetLayouts()[1],
        lights, {static_cast<VkBuffer>(*shadows.getBuffer()), 0, shadows.getSize()}, depth
    );
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
