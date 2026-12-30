#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/Material.hpp>

#include <lug/Graphics/Vulkan/API/Buffer.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

Material::Material(Renderer& renderer) : DescriptorSetCache(renderer) {}

const DescriptorSet* Material::allocate(const BufferPool::SubBuffer& subBuffer) {
    return allocateBuffers(
        _renderer.getPipeline(Pipeline::getModelBaseId())->getPipelineAPI().getLayout()->getDescriptorSetLayouts()[2],
        {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, {static_cast<VkBuffer>(*subBuffer.getBuffer()), 0, subBuffer.getSize()}}}
    );
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
