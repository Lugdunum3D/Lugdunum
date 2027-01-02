#pragma once

#include <cstdint>
#include <unordered_map>
#include <lug/Graphics/Render/RenderScene.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace Technique {

// Owned by a view. The previous submission rarely used the same swapchain slot.
class MotionHistory {
public:
    void reset() { _frame = 0; _valid = false; }

    void begin(uint64_t frame, uint32_t camera, uint64_t revision, const Math::Mat4x4f& viewProjection,
               const ::lug::Graphics::Render::RenderScene& scene) {
        const auto sky = scene.getSkyBox() ? scene.getSkyBox()->getHandle().value : 0u;
        _valid = _frame && frame == _frame + 1 && _camera == camera && revision == _revision &&
                 _scene == scene.getSceneId() && _sky == sky;
        _scene = scene.getSceneId();
        _sky = sky;
        _previous.swap(_current);
        _current.clear();
        // A culled instance can enter this view in the very next frame.
        for (const auto& primitive : scene.getPrimitives()) {
            _current.emplace(primitive.instanceId, primitive.worldTransform);
        }
        if (!_valid) _previous.clear();
        _previousVP = _valid ? _viewProjection : Math::Mat4x4f(0.f);
        _viewProjection = viewProjection;
        _camera = camera;
        _revision = revision;
        _frame = frame;
    }

    bool valid() const { return _valid; }
    const Math::Mat4x4f& previousVP() const { return _previousVP; }

    // An all-zero clip position identifies an instance with no history.
    Math::Mat4x4f previousMVP(const ::lug::Graphics::Render::RenderScene::Primitive& primitive) const {
        const auto it = _previous.find(primitive.instanceId);
        if (it == _previous.end()) return Math::Mat4x4f(0.f);
        return _previousVP * it->second;
    }

private:
    std::unordered_map<uint64_t, Math::Mat4x4f> _current;
    std::unordered_map<uint64_t, Math::Mat4x4f> _previous;
    Math::Mat4x4f _viewProjection{};
    Math::Mat4x4f _previousVP = Math::Mat4x4f(0.f);
    uint64_t _frame{0};
    uint64_t _revision{0};
    uint32_t _camera{0};
    uint32_t _scene{0};
    uint32_t _sky{0};
    bool _valid{false};
};

} // Technique
} // Render
} // Vulkan
} // Graphics
} // lug
