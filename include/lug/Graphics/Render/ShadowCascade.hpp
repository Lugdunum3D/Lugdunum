#pragma once

#include <cstdint>
#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Render/Visibility.hpp>
#include <lug/Math/Geometry/BoundingBox.hpp>
#include <lug/Math/Geometry/Frustum.hpp>

namespace lug {
namespace Graphics {
namespace Render {

class RenderScene;

/// Orthographic light volume covering one slice of the camera frustum.
/// The split distances are positive depths along the camera's forward axis.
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

} // Render
} // Graphics
} // lug
