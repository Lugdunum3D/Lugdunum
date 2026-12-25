#include <lug/Graphics/Vulkan/Render/Queue.hpp>

#include <lug/Graphics/Vulkan/Render/Material.hpp>
#include <lug/Graphics/Scene/Node.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

void Queue::addPrimitiveSet(const Scene::Node& node, const Mesh::PrimitiveSet& primitiveSet,
                            const Resource::SharedPtr<lug::Graphics::Render::Material>& instanceMaterial,
                            const lug::Graphics::Renderer& renderer) {
    const auto material = Resource::SharedPtr<Render::Material>::cast(instanceMaterial);
    if (!material) {
        return;
    }

    const auto* primitiveData = static_cast<const Mesh::PrimitiveSetData*>(primitiveSet._data);
    Pipeline::Id::Model::ExtraPart extra{};
    extra.displayMode = static_cast<uint32_t>(renderer.getDisplayMode());
    extra.antialiasing = static_cast<uint32_t>(renderer.getAntialiasing());
    extra.irradianceMapInfo = material->getIrradianceMap() && material->getIrradianceMap()->getEnvironnementTexture();
    extra.prefilteredMapInfo = material->getPrefilteredMap() && material->getPrefilteredMap()->getEnvironnementTexture();

    const auto pipelineId = Pipeline::Id::createModel(
        primitiveData->pipelineIdPrimitivePart, material->getPipelineId(), extra);
    _primitiveSets[pipelineId].push_back({&node, &primitiveSet, material.get()});
}

void Queue::addLight(Scene::Node& node) {
    _lights[_lightsCount] = &node;
    ++_lightsCount;
}

void Queue::addSkyBox(Resource::SharedPtr<::lug::Graphics::Render::SkyBox> skyBox) {
    _skyBox = Resource::SharedPtr<Render::SkyBox>::cast(skyBox);
}

void Queue::clear() {
    _primitiveSets.clear();
    _lightsCount = 0;
}

const std::map<Render::Pipeline::Id, std::vector<Queue::PrimitiveSetInstance>> Queue::getPrimitiveSets() const {
    return _primitiveSets;
}

const std::vector<Scene::Node*> Queue::getLights() const {
    return _lights;
}

std::size_t Queue::getLightsCount() const {
    return _lightsCount;
}

const Resource::SharedPtr<Render::SkyBox> Queue::getSkyBox() const {
    return _skyBox;
}

} // Render
} // Vulkan
} // Graphics
} // lug
