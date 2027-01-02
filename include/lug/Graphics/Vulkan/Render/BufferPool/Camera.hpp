#pragma once

#include <lug/Graphics/Vulkan/Render/BufferPool/BufferPool.hpp>
#include <lug/Math/Matrix.hpp>
#include <lug/Math/Vector.hpp>

namespace lug {
namespace Graphics {

namespace Render {
namespace Camera {
class Camera;
} // Camera
} // Render

namespace Vulkan {

namespace API {
class CommandBuffer;
} // API

namespace Render {
namespace BufferPool {

struct CameraData {
    Math::Mat4x4f view, projection;
    Math::Vec4f jitter;
};
static_assert(sizeof(CameraData) == 144, "std140 cameraBlock");

class LUG_GRAPHICS_API Camera : public BufferPool<10, sizeof(CameraData)> {
public:
    Camera(Renderer& renderer);

    Camera(const Camera&) = delete;
    Camera(Camera&&) = delete;

    Camera& operator=(const Camera&) = delete;
    Camera& operator=(Camera&&) = delete;

    ~Camera() = default;

    const SubBuffer* allocate(const API::CommandBuffer& cmdBuffer, ::lug::Graphics::Render::Camera::Camera& camera,
                              const Math::Vec4f& jitter);
};

} // BufferPool
} // Render
} // Vulkan
} // Graphics
} // lug
