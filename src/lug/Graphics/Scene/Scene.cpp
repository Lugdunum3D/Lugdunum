#include <lug/Graphics/Scene/Scene.hpp>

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

} // Scene
} // Graphics
} // lug
