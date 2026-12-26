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
    };

    // The scene's distance filter applies to every light type. Shader data only
    // stores a range for point and spot lights and no position for ambient ones.
    struct LightInstance {
        Math::Vec3f worldPosition;
        float range;
        Light::Data data{};
        DirectionalShadowSettings shadows{};
    };

    /// Replace the snapshot and invalidate all previous visibility indices.
    void extract(const Scene::Scene& scene);

    /// Reuse the output storage. A default frustum keeps every primitive.
    void computeVisibility(const Math::Geometry::Frustumf& frustum, Visibility& output) const;

    const std::vector<Primitive>& getPrimitives() const { return _primitives; }
    const std::vector<LightInstance>& getLights() const { return _lights; }
    // The first enabled directional light owns the single cascade, before per-view filtering.
    const LightInstance* getShadowLight() const {
        return _shadowLightIndex < _lights.size() ? &_lights[_shadowLightIndex] : nullptr;
    }
    const Resource::SharedPtr<SkyBox>& getSkyBox() const { return _skyBox; }

private:
    void extractNode(const Scene::Node& node);

    std::vector<Primitive> _primitives;
    std::vector<LightInstance> _lights;
    std::size_t _shadowLightIndex{static_cast<std::size_t>(-1)};
    Resource::SharedPtr<SkyBox> _skyBox;
};

} // Render
} // Graphics
} // lug
