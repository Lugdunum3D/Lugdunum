#include <lug/Graphics/Render/View.hpp>
#include <algorithm>
#include <cmath>
#include <utility>
#include <lug/Graphics/Render/RenderScene.hpp>
#include <lug/Graphics/Render/Target.hpp>
#include <lug/Graphics/Scene/Node.hpp>

namespace lug {
namespace Graphics {
namespace Render {

View::View(const Target* renderTarget) : _renderTarget{renderTarget} {}

Math::Geometry::Frustumf View::getCullingFrustum() const {
    return isFrustumFrozen() ? _frozenFrustum : getLiveCullingFrustum();
}

Math::Geometry::Frustumf View::getLiveCullingFrustum() const {
    if (!_frustumCullingEnabled || !_camera || !_camera->getParent()) {
        return {};
    }
    return Math::Geometry::Frustumf::fromViewProjection(_camera->getProjectionMatrix() * _camera->getViewMatrix());
}

const ShadowCascade& View::getShadowCascade() const {
    static const ShadowCascade empty;
    return _shadowCascades.layout.count > 1 ? empty : _shadowCascades.layers[0];
}

void View::updateShadowCascade(const RenderScene& scene) {
    // Follow the live camera even when its visibility query is frozen or disabled.
    const auto* light = scene.getShadowLight();
    using Error = DirectionalShadowCascades::Error;
    if (!_camera || !_camera->getParent() || !light) {
        if (_shadowCascades.layout.count || _shadowCascades.error != Error::None) {
            _shadowCascades = {};
        }
        return;
    }

    const auto& settings = light->shadows;
    const auto& projection = _camera->getProjectionMatrix();
    // In both engine projections the last row determines whether clip W depends on depth.
    const bool orthographic = projection(3, 2) == 0.f;
    const auto layout = ShadowCascadeLayout::compute(_camera->getZNear(), _camera->getZFar(), settings, orthographic);
    if (!layout.count || !settings.resolution) {
        _shadowCascades = {};
        _shadowCascades.error = !layout.count ? Error::InvalidLayout : Error::InvalidProjection;
        return;
    }

    const auto& world = _camera->getParent()->getTransform();
    for (uint8_t i = 0; i < layout.count; ++i) {
        auto cascade = ShadowCascade::fit(world, projection, layout.coverageNear(i), layout.intervals[i].farDepth,
                                         light->data.direction, settings.resolution, settings.stabilize);
        auto& layer = _shadowCascades.layers[i];
        // Reuse each list independently. Off-screen casters may affect more than one map.
        cascade.casters.primitiveIndices.swap(layer.casters.primitiveIndices);
        cascade.selectCasters(scene);
        if (!cascade.isValid()) {
            _shadowCascades = {};
            _shadowCascades.error = Error::InvalidProjection;
            return;
        }
        if (settings.biasEnabled) {
            if (std::isfinite(settings.depthBias) && settings.depthBias > 0.f) {
                cascade.depthBiasTexels = settings.depthBias;
            }
            if (std::isfinite(settings.slopeBias) && settings.slopeBias > 0.f) {
                cascade.slopeBias = settings.slopeBias;
            }
        }
        layer = std::move(cascade);
    }
    for (uint8_t i = layout.count; i < _shadowCascades.layout.count; ++i) {
        _shadowCascades.layers[i] = {};
    }
    _shadowCascades.layout = layout;
    _shadowCascades.error = Error::None;
}

void View::setFrustumFrozen(bool frozen) {
    if (!frozen) {
        _frozenFrustum = {};
        return;
    }
    if (isFrustumFrozen() || !_frustumCullingEnabled || !_camera || !_camera->getParent()) {
        return;
    }

    const auto matrix = _camera->getProjectionMatrix() * _camera->getViewMatrix();
    _frozenFrustum = Math::Geometry::Frustumf::fromViewProjection(matrix);
    if (_frozenFrustum.isValid()) {
        _frozenInverseViewProjection = matrix.inverse();
    }
}

void View::update() {
    // A positive fractional viewport still needs a drawable pixel on a tiny target.
    const auto pixels = [](float size) { return size > 0.f && size < 1.f ? 1.f : size; };
    _viewport = {
        {                                                               // offset
            _renderTarget->getWidth() * _info.viewport.offset.x,        // x
            _renderTarget->getHeight() * _info.viewport.offset.y        // y
        },

        {                                                               // extent
            pixels(_renderTarget->getWidth() * _info.viewport.extent.width),
            pixels(_renderTarget->getHeight() * _info.viewport.extent.height)
        },

        _info.viewport.minDepth,                                        // minDepth
        _info.viewport.maxDepth                                         // maxDepth
    };

    _scissor = {
        {                                                               // offset
            _renderTarget->getWidth() * _info.scissor.offset.x,         // x
            _renderTarget->getHeight() * _info.scissor.offset.y         // y
        },

        {                                                               // extent
            pixels(_renderTarget->getWidth() * _info.scissor.extent.width),
            pixels(_renderTarget->getHeight() * _info.scissor.extent.height)
        }
    };

    if (_camera) {
        _camera->needUpdateProj();
    }
}

void View::init(View::InitInfo& initInfo) {
    _info = std::move(initInfo);
    attachCamera(std::move(_info.camera));

    update();
}

} // Render
} // Graphics
} // lug
