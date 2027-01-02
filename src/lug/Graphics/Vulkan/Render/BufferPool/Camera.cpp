#include <lug/Graphics/Vulkan/Render/BufferPool/Camera.hpp>

#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace BufferPool {

Camera::Camera(Renderer& renderer) : BufferPool(renderer, {
    renderer.getDevice().getQueue("queue_graphics")->getQueueFamily()->getIdx(),
    renderer.getDevice().getQueue("queue_transfer")->getQueueFamily()->getIdx()
}) {}

const SubBuffer* Camera::allocate(const API::CommandBuffer& cmdBuffer, ::lug::Graphics::Render::Camera::Camera& camera,
                                  const Math::Vec4f& jitter) {
    // Each temporal view writes its own slice even while its camera is stationary.
    const auto& result = BufferPool::allocate(camera.getHandle().value, camera.isDirty() || _renderer.hasTemporalJitter());
    camera.clearDirty();

    if (std::get<0>(result) && std::get<1>(result)) {
        // Update the buffer if the BufferPool told us that we need to
        const CameraData cameraData{camera.getViewMatrix(), camera.getProjectionMatrix(), jitter};

        cmdBuffer.updateBuffer(*std::get<1>(result)->getBuffer(), &cameraData, sizeof(cameraData), std::get<1>(result)->getOffset());
    }

    return std::get<1>(result);
}

} // BufferPool
} // Render
} // Vulkan
} // Graphics
} // lug
