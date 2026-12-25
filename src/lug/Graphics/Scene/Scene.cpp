#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/Scene/Scene.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Scene {

Scene::Scene(const std::string& name) : Resource(Resource::Type::Scene, name), _root{*this, "root"} {}

Node* Scene::createSceneNode(const std::string& name) {
    _nodes.emplace_back(*this, name);

    Node* node = &_nodes.back();

    return node;
}

Node* Scene::getSceneNode(const std::string& name) {
    return _root.getNode(name);
}

const Node* Scene::getSceneNode(const std::string& name) const {
    return _root.getNode(name);
}

void Scene::fetchVisibleObjects(const Renderer& renderer, const Math::Geometry::Frustumf& frustum,
                                const Render::Camera::Camera& camera, Render::Queue& renderQueue,
                                RenderStats::Culling& stats) const {
    renderQueue.addSkyBox(_skyBox);
    _root.fetchVisibleObjects(renderer, frustum, camera, renderQueue, stats);
}

} // Scene
} // Graphics
} // lug
