template <typename T>
inline Frustum<T> Frustum<T>::fromViewProjection(const Matrix<4, 4, T>& viewProjection) {
    // A singular transform can still produce six nonzero plane normals.
    const T determinant = viewProjection.det();
    if (determinant == 0 || !std::isfinite(determinant)) {
        return {};
    }

    Frustum result;
    for (uint8_t col = 0; col < 4; ++col) {
        const T x = viewProjection(0, col);
        const T y = viewProjection(1, col);
        const T z = viewProjection(2, col);
        const T w = viewProjection(3, col);

        // Combine rows to express -w <= x,y <= w and 0 <= z <= w in world space.
        // Keep clip-space units. Spheres scale their world radius by the plane normal length.
        result._planes[0](col) = w + x;
        result._planes[1](col) = w - x;
        result._planes[2](col) = w + y;
        result._planes[3](col) = w - y;
        result._planes[4](col) = z;
        result._planes[5](col) = w - z;

        // Allow for rounding in the four-term dot products. Use the original
        // coefficients because w - z can lose most of its precision at the far plane.
        const T largest = (std::max)({std::abs(x), std::abs(y), std::abs(z)});
        result._roundoff(col) = T(4) * std::numeric_limits<T>::epsilon() * (std::abs(w) + largest);
    }

    for (std::size_t i = 0; i < result._planes.size(); ++i) {
        const auto& plane = result._planes[i];
        if (!std::isfinite(plane.x()) || !std::isfinite(plane.y()) ||
            !std::isfinite(plane.z()) || !std::isfinite(plane.w()) ||
            (plane.x() == 0 && plane.y() == 0 && plane.z() == 0)) {
            return {};
        }
        result._normalLengths[i] = std::hypot(std::hypot(plane.x(), plane.y()), plane.z());
    }
    result._valid = true;
    return result;
}

template <typename T>
inline bool Frustum<T>::isValid() const {
    return _valid;
}

template <typename T>
inline bool Frustum<T>::intersects(const BoundingBox<T>& box) const {
    if (!_valid || !box.isValid()) {
        return true;
    }

    const auto& lo = box.getMin();
    const auto& hi = box.getMax();
    T tolerance = _roundoff.w();
    for (uint8_t axis = 0; axis < 3; ++axis) {
        tolerance += _roundoff(axis) * (std::max)(std::abs(lo(axis)), std::abs(hi(axis)));
    }

    for (const auto& plane : _planes) {
        // The support vertex maximizes the plane equation over the entire box.
        const T x = plane.x() >= 0 ? hi.x() : lo.x();
        const T y = plane.y() >= 0 ? hi.y() : lo.y();
        const T z = plane.z() >= 0 ? hi.z() : lo.z();
        const T maximum = plane.x() * x + plane.y() * y + plane.z() * z + plane.w();
        if (maximum < -tolerance && std::isfinite(maximum)) {
            return false;
        }
    }
    return true;
}

template <typename T>
inline bool Frustum<T>::intersectsSphere(const Vector<3, T>& center, T sphereRadius) const {
    if (!_valid || !std::isfinite(sphereRadius) || sphereRadius < T(0)) {
        return true;
    }

    // Bound the same plane extraction and dot-product errors as for a box.
    T tolerance = _roundoff.w();
    for (uint8_t axis = 0; axis < 3; ++axis) {
        tolerance += _roundoff(axis) * (std::abs(center(axis)) + sphereRadius);
    }

    for (std::size_t i = 0; i < _planes.size(); ++i) {
        const auto& plane = _planes[i];
        const T maximum = plane.x() * center.x() + plane.y() * center.y() + plane.z() * center.z()
                        + plane.w() + sphereRadius * _normalLengths[i];
        if (maximum < -tolerance && std::isfinite(maximum)) {
            return false;
        }
    }
    return true;
}
