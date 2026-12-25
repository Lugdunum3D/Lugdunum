#pragma once

#include <lug/Graphics/Vulkan/Render/BufferPool/SubBuffer.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/DescriptorSetCache.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

class LUG_GRAPHICS_API Camera : public DescriptorSetCache {
public:
    Camera(Renderer& renderer);

    Camera(const Camera&) = delete;
    Camera(Camera&&) = delete;

    Camera& operator=(const Camera&) = delete;
    Camera& operator=(Camera&&) = delete;

    ~Camera() = default;

    const DescriptorSet* allocate(const BufferPool::SubBuffer& cameraSubBuffer, const BufferPool::SubBuffer& bloomSubBuffer);
};

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
