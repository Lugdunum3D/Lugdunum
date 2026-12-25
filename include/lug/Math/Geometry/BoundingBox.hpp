#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>
#include <lug/Math/Vector.hpp>

namespace lug {
namespace Math {
namespace Geometry {

/// Axis-aligned bounds with inclusive faces. A point or a flat box is valid.
template <typename T = float>
class BoundingBox {
    static_assert(std::is_floating_point<T>::value, "BoundingBox requires floating-point coordinates");

public:
    /// An empty box can be expanded without including the origin.
    BoundingBox();
    /// Inverted or non-finite bounds produce an empty box.
    BoundingBox(const Vector<3, T>& min, const Vector<3, T>& max);

    bool isValid() const;
    const Vector<3, T>& getMin() const;
    const Vector<3, T>& getMax() const;

    /// Center, size and half extent are zero for an empty box.
    Vector<3, T> getCenter() const;
    Vector<3, T> getSize() const;
    Vector<3, T> getHalfExtent() const;

    /// Include a finite point. Non-finite points are ignored.
    void expand(const Vector<3, T>& point);
    void merge(const BoundingBox& other);

    bool contains(const Vector<3, T>& point) const;
    bool intersects(const BoundingBox& other) const;

    /// Enclose this box after an affine transformation (no perspective projection).
    BoundingBox transformed(const Matrix<4, 4, T>& transform) const;

private:
    Vector<3, T> _min;
    Vector<3, T> _max;
};

using BoundingBoxf = BoundingBox<float>;
using BoundingBoxd = BoundingBox<double>;

#include <lug/Math/Geometry/BoundingBox.inl>

} // Geometry
} // Math
} // lug
