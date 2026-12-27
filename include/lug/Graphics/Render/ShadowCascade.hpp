#pragma once

#include <array>
#include <cstdint>
#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Render/ShadowMapStats.hpp>
#include <lug/Graphics/Render/Visibility.hpp>
#include <lug/Math/Geometry/BoundingBox.hpp>
#include <lug/Math/Geometry/Frustum.hpp>

namespace lug {
namespace Graphics {
namespace Render {

class RenderScene;
struct DirectionalShadowSettings;

/// Per-view visualization. Values match shadowBlock.debugMode in forward/shader.frag.
enum class ShadowDebugMode : uint32_t { Normal, Cascades, Transitions };

/// Logical intervals in linear camera depth. The last interval includes its far plane.
struct LUG_GRAPHICS_API ShadowCascadeLayout {
    struct Interval {
        float nearDepth{0.f};
        float farDepth{0.f};
        float blendStart{0.f}; // Equal to farDepth for the last split or when blending is off.
    };

    uint8_t count{0};
    std::array<Interval, MaxShadowCascades> intervals{};

    /// The next map must already cover the outgoing interval's blend band.
    float coverageNear(uint8_t index) const {
        return index ? intervals[index - 1].blendStart : intervals[0].nearDepth;
    }

    /// Invalid or unrepresentable intervals produce an empty layout.
    static ShadowCascadeLayout compute(float cameraNear, float cameraFar, const DirectionalShadowSettings& settings,
                                       bool orthographic = false);
};

/// Orthographic light volume covering one slice of the camera frustum.
/// splitNear and splitFar bound the fitted slice, including any incoming blend band.
struct LUG_GRAPHICS_API ShadowCascade {
    Math::Mat4x4f view{Math::Mat4x4f::identity()};
    Math::Mat4x4f projection{Math::Mat4x4f::identity()};
    Math::Geometry::Frustumf frustum; // Full map volume, which may contain unselected primitives.
    float splitNear{0.0f};
    float splitFar{0.0f};
    // Signed light-space planes after accounting for casters upstream of the camera slice.
    float lightNear{0.0f};
    float lightFar{0.0f};
    bool stabilized{false};
    uint32_t mapResolution{0}; // Requested by the view, independent of stabilization. Zero disables allocation.

    // Effective settings for this view, zero when bias is disabled.
    float depthBiasTexels{0.f};
    float slopeBias{0.f};
    float getNormalizedDepthBias() const;

    // All bounds use the same light view. The caster query can be tighter than the map.
    Math::Geometry::BoundingBoxf projectionBounds; // Map footprint and depth before extending towards the light.
    Math::Geometry::BoundingBoxf receiverBounds;   // Camera slice padded for the filter footprint in XY.
    Math::Geometry::BoundingBoxf casterBounds; // Union of selected, known bounds only.
    Visibility casters; // Candidates count only primitives with castShadows enabled.

    bool isValid() const { return frustum.isValid(); }

    /// The world-space direction follows the light rays. Invalid input returns an empty cascade.
    /// A map reserves two texels per edge, plus half a texel for snapping when stabilized.
    /// Resolution zero gives the unpadded camera slice for geometry-only queries.
    static ShadowCascade fit(const Math::Mat4x4f& cameraToWorld, const Math::Mat4x4f& cameraProjection,
                             float splitNear, float splitFar, const Math::Vec3f& lightDirection,
                             uint32_t resolution = 0, bool stabilize = true);

    /// Query the full snapshot and refit the depth range from scratch, even on repeated calls.
    void selectCasters(const RenderScene& scene);

private:
    void updateProjection(float extension);
};

/// Per-view result for one snapshot. Only the first layout.count layers are active.
struct DirectionalShadowCascades {
    // An empty result without an error means that the view has no active shadow light or camera.
    enum class Error : uint8_t { None, InvalidLayout, InvalidProjection };
    Error error{Error::None};
    ShadowCascadeLayout layout;
    std::array<ShadowCascade, MaxShadowCascades> layers;
};

} // Render
} // Graphics
} // lug
