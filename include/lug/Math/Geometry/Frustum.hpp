#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <type_traits>
#include <lug/Math/Geometry/BoundingBox.hpp>

namespace lug {
namespace Math {
namespace Geometry {

/// Six inward-facing half-spaces for a projection with depth in [0, 1].
template <typename T = float>
class Frustum {
    static_assert(std::is_floating_point<T>::value, "Frustum requires floating-point coordinates");

public:
    /// A default frustum disables culling.
    Frustum() = default;
    static Frustum fromViewProjection(const Matrix<4, 4, T>& viewProjection);

    bool isValid() const;

    /// Conservative visibility test. Only reject a box entirely outside one plane.
    /// Keep touching boxes and treat missing bounds or an invalid frustum as visible.
    bool intersects(const BoundingBox<T>& box) const;

    /// Keep a sphere unless one plane excludes it completely. Radius is in world units.
    bool intersectsSphere(const Vector<3, T>& center, T sphereRadius) const;

private:
    std::array<Vector<4, T>, 6> _planes{};
    std::array<T, 6> _normalLengths{};
    Vector<4, T> _roundoff{};
    bool _valid{false};
};

using Frustumf = Frustum<float>;
using Frustumd = Frustum<double>;

#include <lug/Math/Geometry/Frustum.inl>

} // Geometry
} // Math
} // lug
