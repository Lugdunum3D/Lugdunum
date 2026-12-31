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
                                     VkDescriptorBufferInfo grid, const VkDescriptorImageInfo& depth) {
    return allocateBuffers(
        _renderer.getPipeline(Pipeline::getModelBaseId())->getPipelineAPI().getLayout()->getDescriptorSetLayouts()[1],
        {
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, lights},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, {static_cast<VkBuffer>(*shadows.getBuffer()), 0, shadows.getSize()}},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, grid}
        },
        {depth}
    );
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
