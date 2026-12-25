#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Scene/Scene.hpp>
#include <lug/Graphics/Render/Queue.hpp>

namespace lug {
namespace Graphics {
namespace Scene {

Node::Node(Scene& scene, const std::string& name) : ::lug::Graphics::Node(name), _scene(scene) {}

Node* Node::createSceneNode(const std::string& name) {
    return _scene.createSceneNode(name);
}

void Node::attachLight(Resource::SharedPtr<Render::Light> light) {
    _light = light;
}

void Node::attachMeshInstance(Resource::SharedPtr<Render::Mesh> mesh, Resource::SharedPtr<Render::Material> material) {
    if (!mesh) {
        detachMeshInstance();
        return;
    }
    const auto& primitiveSets = mesh->getPrimitiveSets();
    if (_meshInstance.mesh.get() != mesh.get()) {
        _meshInstance.mesh = mesh;
        _meshInstance.worldBounds.resize(primitiveSets.size());
        _worldBoundsDirty = true;
    }

    if (material) {
        _meshInstance.materials.assign(primitiveSets.size(), material);
    } else {
        _meshInstance.materials.resize(primitiveSets.size());
        for (uint32_t i = 0; i < primitiveSets.size(); ++i) {
            _meshInstance.materials[i] = primitiveSets[i].material;
        }
    }
}

void Node::detachMeshInstance() {
    _meshInstance = {};
    _worldBoundsDirty = true;
}

const Node::MeshInstance* Node::getMeshInstance() const {
    if (!_meshInstance.mesh) {
        return nullptr;
    }

    if (_worldBoundsDirty) {
        const auto& transform = getTransform();
        const auto& primitives = _meshInstance.mesh->getPrimitiveSets();
        for (size_t i = 0; i < primitives.size(); ++i) {
            _meshInstance.worldBounds[i] = primitives[i].localBounds.transformed(transform);
        }
        _worldBoundsDirty = false;
    }

    return &_meshInstance;
}

void Node::attachCamera(Resource::SharedPtr<Render::Camera::Camera> camera) {
    camera->setParent(this);
    _camera = std::move(camera);
}

void Node::fetchVisibleObjects(const Renderer& renderer, const Math::Geometry::Frustumf& frustum,
                               const Render::Camera::Camera& camera, Render::Queue& renderQueue,
                               RenderStats::Culling& stats) const {
    for (const auto& child : _children) {
        static_cast<const Node*>(child)->fetchVisibleObjects(renderer, frustum, camera, renderQueue, stats);
    }

    if (const auto* instance = getMeshInstance()) {
        const auto& primitives = instance->mesh->getPrimitiveSets();
        // Keep the original index for both bounds and material overrides.
        for (size_t i = 0; i < primitives.size(); ++i) {
            const auto& bounds = instance->worldBounds[i];
            const auto triangles = primitives[i].getTriangleCount();
            ++stats.candidatePrimitiveSets;
            stats.candidateTriangles += triangles;
            if (!frustum.intersects(bounds)) {
                ++stats.culledPrimitiveSets;
                stats.culledTriangles += triangles;
                continue;
            }
            if (!bounds.isValid()) {
                ++stats.invalidBounds;
            }

            const auto& material = instance->materials[i] ? instance->materials[i] : primitives[i].material;
            if (material) {
                renderQueue.addPrimitiveSet(*this, primitives[i], material, renderer);
            }
        }
    }

    // Check the distance with the light
    if (_light && (_light->getDistance() == 0.0f || _light->getDistance() >= fabs((Math::Vec3f(getAbsolutePosition() - camera.getParent()->getAbsolutePosition())).length()))) {
        renderQueue.addLight(*const_cast<Node*>(this));
    }
}

void Node::needUpdate() {
    _worldBoundsDirty = true;
    ::lug::Graphics::Node::needUpdate();
    ::lug::Graphics::Render::DirtyObject::setDirty();

    if (_camera) {
        _camera->needUpdateView();
    }
}

} // Scene
} // Graphics
} // lug
