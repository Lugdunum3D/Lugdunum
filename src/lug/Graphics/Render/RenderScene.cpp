#include <lug/Graphics/Render/RenderScene.hpp>
#include <cmath>

#include <lug/Graphics/Scene/Scene.hpp>

namespace lug {
namespace Graphics {
namespace Render {

void RenderScene::extract(const Scene::Scene& scene) {
    _sceneId = scene.getHandle().value;
    _primitives.clear();
    _lights.clear();
    _shadowLightIndex = static_cast<std::size_t>(-1);
    _skyBox = scene.getSkyBox();
    extractNode(scene.getRoot());
}

void RenderScene::extractNode(const Scene::Node& node) {
    // Visit children before their parent, including primitives attached to the root.
    for (const auto* child : node.getChildren()) {
        extractNode(*static_cast<const Scene::Node*>(child));
    }

    if (const auto* instance = node.getMeshInstance()) {
        const auto& transform = node.getTransform();
        const auto& parts = instance->mesh->getPrimitiveSets();
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const auto& material = instance->materials[i] ? instance->materials[i] : parts[i].material;
            _primitives.push_back({&parts[i], material, transform, instance->worldBounds[i],
                                   parts[i].getTriangleCount(), instance->castShadows, instance->id});
        }
    }

    if (const auto* light = node.getLight()) {
        Light::Data data{};
        light->getData(data, node);
        // Keep invalid local ranges out of both the view statistics and the GPU buffer.
        if (data.distance < 0.f || std::isnan(data.distance)) {
            return;
        }
        if (std::isinf(data.distance)) {
            data.distance = 0.f;
        }
        _lights.push_back({data, light->getDirectionalShadowSettings()});
        if (!getShadowLight() && light->getType() == Light::Type::Directional && _lights.back().shadows.enabled) {
            _shadowLightIndex = _lights.size() - 1;
        }
    }
}

void RenderScene::computeVisibility(const Math::Geometry::Frustumf& frustum, Visibility& output) const {
    output.primitiveIndices.clear();
    output.primitiveIndices.reserve(_primitives.size());
    auto& stats = output.stats;
    stats = {};
    for (std::size_t i = 0; i < _primitives.size(); ++i) {
        const auto& primitive = _primitives[i];
        ++stats.candidatePrimitiveSets;
        stats.candidateTriangles += primitive.triangleCount;
        if (!frustum.intersects(primitive.worldBounds)) {
            ++stats.culledPrimitiveSets;
            stats.culledTriangles += primitive.triangleCount;
            continue;
        }
        if (!primitive.worldBounds.isValid()) {
            ++stats.invalidBounds;
        }
        output.primitiveIndices.push_back(i);
    }
}

} // Render
} // Graphics
} // lug
