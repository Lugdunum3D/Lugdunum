#include <lug/Graphics/Vulkan/Render/Queue.hpp>

#include <lug/Graphics/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

void Queue::build(const RenderScene& scene, const ::lug::Graphics::Render::Visibility& visibility,
                  const Math::Geometry::Frustumf& lightFrustum, const ::lug::Graphics::Renderer& renderer) {
    clear();
    _skyBox = Resource::SharedPtr<Render::SkyBox>::cast(scene.getSkyBox());

    for (const auto& light : scene.getLights()) {
        if (light.isVisible(lightFrustum)) {
            if (&light == scene.getShadowLight() && light.shadows.samplingEnabled) {
                _shadowLightIndex = _lights.size();
            }
            _lights.push_back(light.data);
        }
    }

    Pipeline::Id::Model::ExtraPart extra{};
    extra.motionVectors = renderer.hasMotionVectors();
    extra.displayMode = static_cast<uint32_t>(renderer.getDisplayMode());
    extra.antialiasing = static_cast<uint32_t>(renderer.getAntialiasing());
    const bool alphaToCoverage = renderer.isAlphaToCoverageEnabled() &&
                                 renderer.getAntialiasing() != ::lug::Graphics::Renderer::Antialiasing::NoAA;
    for (auto index : visibility.primitiveIndices) {
        const auto& primitive = scene.getPrimitives()[index];
        const auto material = Resource::SharedPtr<Render::Material>::cast(primitive.material);
        if (!material) {
            continue;
        }

        const auto* primitiveData = static_cast<const Mesh::PrimitiveSetData*>(primitive.primitiveSet->_data);
        extra.irradianceMapInfo = material->getIrradianceMap() && material->getIrradianceMap()->getEnvironnementTexture();
        extra.prefilteredMapInfo = material->getPrefilteredMap() && material->getPrefilteredMap()->getEnvironnementTexture();
        extra.alphaToCoverage = alphaToCoverage && material->getConstants().alphaCutoff > 0.f;
        const auto pipelineId = Pipeline::Id::createModel(
            primitiveData->pipelineIdPrimitivePart, material->getPipelineId(), extra);
        _primitiveSets[pipelineId].push_back({&primitive, material.get()});
    }
}

void Queue::clear() {
    _primitiveSets.clear();
    _lights.clear();
    _shadowLightIndex = static_cast<std::size_t>(-1);
    _skyBox = nullptr;
}

} // Render
} // Vulkan
} // Graphics
} // lug
