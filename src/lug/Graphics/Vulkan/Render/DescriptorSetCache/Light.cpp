#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/Light.hpp>

#include <lug/Graphics/Vulkan/API/Buffer.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

Light::Light(Renderer& renderer) : DescriptorSetCache(renderer) {}

const DescriptorSet* Light::allocate(const BufferPool::SubBuffer& subBuffer) {
    return allocateBuffers(
        _renderer.getPipeline(Pipeline::getModelBaseId())->getPipelineAPI().getLayout()->getDescriptorSetLayouts()[1],
        {{static_cast<VkBuffer>(*subBuffer.getBuffer()), 0, subBuffer.getSize()}}
    );
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
