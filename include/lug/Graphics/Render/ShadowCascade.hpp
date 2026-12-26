#pragma once

#include <lug/Graphics/Export.hpp>
#include <lug/Math/Geometry/Frustum.hpp>

namespace lug {
namespace Graphics {
namespace Render {

/// Orthographic light volume covering one slice of the camera frustum.
/// The split distances are positive depths along the camera's forward axis.
struct LUG_GRAPHICS_API ShadowCascade {
    Math::Mat4x4f view{Math::Mat4x4f::identity()};
    Math::Mat4x4f projection{Math::Mat4x4f::identity()};
    Math::Geometry::Frustumf frustum;
    float splitNear{0.0f};
    float splitFar{0.0f};

    bool isValid() const { return frustum.isValid(); }

    /// The world-space direction follows the light rays. Invalid input returns an empty cascade.
    static ShadowCascade fit(const Math::Mat4x4f& cameraToWorld, const Math::Mat4x4f& cameraProjection,
                             float splitNear, float splitFar, const Math::Vec3f& lightDirection);
};

} // Render
} // Graphics
} // lug
