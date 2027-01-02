#pragma once

#include <vector>
#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/Render/Mesh.hpp>
#include <lug/Graphics/Render/SkyBox.hpp>
#include <lug/Graphics/Render/Visibility.hpp>
#include <lug/Math/Geometry/Frustum.hpp>

namespace lug {
namespace Graphics {

namespace Scene {
class Node;
class Scene;
} // Scene

namespace Render {

/// Camera-independent snapshot for one frame. Meshes, materials and the skybox
/// must remain alive and unchanged while the snapshot is in use.
class LUG_GRAPHICS_API RenderScene {
public:
    struct Primitive {
        const Mesh::PrimitiveSet* primitiveSet;
        Resource::SharedPtr<Material> material;
        Math::Mat4x4f worldTransform;
        Math::Geometry::BoundingBoxf worldBounds;
        uint32_t triangleCount;
        bool castShadows{true};
        uint64_t instanceId{0};
    };

    struct LightInstance {
        Light::Data data{};
        DirectionalShadowSettings shadows{};

        bool isVisible(const Math::Geometry::Frustumf& frustum) const {
            // The shader receives zero for global and unlimited lights.
            // A sphere also encloses the spot cone, tested per fragment.
            return data.distance == 0.f || frustum.intersectsSphere(data.position, data.distance);
        }
    };

    /// Replace the snapshot and invalidate all previous visibility indices.
    void extract(const Scene::Scene& scene);

    /// Reuse the output storage. A default frustum keeps every primitive.
    void computeVisibility(const Math::Geometry::Frustumf& frustum, Visibility& output) const;

    const std::vector<Primitive>& getPrimitives() const { return _primitives; }
    const std::vector<LightInstance>& getLights() const { return _lights; }
    // The first enabled directional light supplies the settings for all views.
    const LightInstance* getShadowLight() const {
        return _shadowLightIndex < _lights.size() ? &_lights[_shadowLightIndex] : nullptr;
    }
    const Resource::SharedPtr<SkyBox>& getSkyBox() const { return _skyBox; }
    uint32_t getSceneId() const { return _sceneId; }

private:
    void extractNode(const Scene::Node& node);

    uint32_t _sceneId{0};
    std::vector<Primitive> _primitives;
    std::vector<LightInstance> _lights;
    std::size_t _shadowLightIndex{static_cast<std::size_t>(-1)};
    Resource::SharedPtr<SkyBox> _skyBox;
};

} // Render
} // Graphics
} // lug
