#pragma once

#include <map>
#include <vector>

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Render/RenderScene.hpp>
#include <lug/Graphics/Vulkan/Render/Material.hpp>
#include <lug/Graphics/Vulkan/Render/Mesh.hpp>
#include <lug/Graphics/Vulkan/Render/SkyBox.hpp>

namespace lug {
namespace Graphics {

class Renderer;

namespace Vulkan {
namespace Render {

/// Pipeline batches for one view. The source snapshot must outlive the queue.
class LUG_GRAPHICS_API Queue final {
public:
    using RenderScene = ::lug::Graphics::Render::RenderScene;
    using LightData = ::lug::Graphics::Render::Light::Data;

    struct PrimitiveSetInstance {
        const RenderScene::Primitive* primitive;
        Render::Material* material;
    };
    using Batches = std::map<Render::Pipeline::Id, std::vector<PrimitiveSetInstance>>;

    Queue() = default;
    Queue(const Queue&) = delete;
    Queue(Queue&&) = delete;
    Queue& operator=(const Queue&) = delete;
    Queue& operator=(Queue&&) = delete;

    void build(const RenderScene& scene, const ::lug::Graphics::Render::Visibility& visibility,
               const Math::Vec3f& eye, const ::lug::Graphics::Renderer& renderer);
    void clear();

    const Batches& getPrimitiveSets() const { return _primitiveSets; }
    const std::vector<LightData>& getLights() const { return _lights; }
    // Return the shader's batch-local index, or -1 when this batch has no shadow light.
    int32_t getShadowLightIndex(std::size_t first, uint32_t count) const {
        return _shadowLightIndex >= first && _shadowLightIndex - first < count
            ? static_cast<int32_t>(_shadowLightIndex - first) : -1;
    }
    const Resource::SharedPtr<Render::SkyBox>& getSkyBox() const { return _skyBox; }

private:
    Batches _primitiveSets;
    std::vector<LightData> _lights;
    std::size_t _shadowLightIndex{static_cast<std::size_t>(-1)};
    Resource::SharedPtr<Render::SkyBox> _skyBox{nullptr};
};

} // Render
} // Vulkan
} // Graphics
} // lug
