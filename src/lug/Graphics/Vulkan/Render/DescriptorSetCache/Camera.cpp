#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/Camera.hpp>

#include <lug/Graphics/Vulkan/API/Buffer.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

Camera::Camera(Renderer& renderer) : DescriptorSetCache(renderer) {}

const DescriptorSet* Camera::allocate(const BufferPool::SubBuffer& cameraSubBuffer, const BufferPool::SubBuffer& bloomSubBuffer) {
    // Sub-buffer offsets are supplied dynamically when binding the set.
    return allocateBuffers(
        _renderer.getPipeline(Pipeline::getModelBaseId())->getPipelineAPI().getLayout()->getDescriptorSetLayouts()[0],
        {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, {static_cast<VkBuffer>(*cameraSubBuffer.getBuffer()), 0, cameraSubBuffer.getSize()}},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, {static_cast<VkBuffer>(*bloomSubBuffer.getBuffer()), 0, bloomSubBuffer.getSize()}}
        }
    );
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
