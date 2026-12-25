#include <lug/Graphics/Render/Camera/Camera.hpp>

#include <chrono>
#include <lug/Graphics/Render/View.hpp>
#include <lug/Graphics/Scene/Scene.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Render {
namespace Camera {

Camera::Camera(const std::string& name) : Resource(Resource::Type::Camera, name) {}

void Camera::lookAt(const Math::Vec3f& targetPosition, const Math::Vec3f& up, Node::TransformSpace space) {
    if (_parent) {
        _parent->lookAt(targetPosition, {0.0f, 0.0f, -1.0f}, up, space);
    } else {
        LUG_LOG.warn("Camera: Attempt to use lookAt on a Camera without parent");
    }
}

RenderStats::Culling Camera::update(const Renderer& renderer, const View& renderView, Queue& renderQueue) {
    RenderStats::Culling stats;
    if (_parent) {
        const auto start = std::chrono::steady_clock::now();
        _parent->getScene().fetchVisibleObjects(renderer, renderView.getCullingFrustum(), *this, renderQueue, stats);
        const auto elapsed = std::chrono::steady_clock::now() - start;
        stats.queueBuildTimeMs = std::chrono::duration<float, std::milli>(elapsed).count();
    }
    return stats;
}

void Camera::updateView() {
    _viewMatrix = _parent->getTransform().inverse();
    _needUpdateView = false;
}

} // Camera
} // Render
} // Graphics
} // lug
