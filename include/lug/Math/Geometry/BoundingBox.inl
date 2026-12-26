template <typename T>
inline BoundingBox<T>::BoundingBox() :
    _min(std::numeric_limits<T>::infinity()),
    _max(-std::numeric_limits<T>::infinity()) {}

template <typename T>
inline BoundingBox<T>::BoundingBox(const Vector<3, T>& min, const Vector<3, T>& max) :
    _min(min), _max(max) {
    if (!isValid()) {
        *this = BoundingBox{};
    }
}

template <typename T>
inline bool BoundingBox<T>::isValid() const {
    for (uint8_t i = 0; i < 3; ++i) {
        if (_min(i) > _max(i) || !std::isfinite(_min(i)) || !std::isfinite(_max(i))) {
            return false;
        }
    }
    return true;
}

template <typename T>
inline const Vector<3, T>& BoundingBox<T>::getMin() const {
    return _min;
}

template <typename T>
inline const Vector<3, T>& BoundingBox<T>::getMax() const {
    return _max;
}

template <typename T>
inline Vector<3, T> BoundingBox<T>::getCenter() const {
    if (!isValid()) {
        return Vector<3, T>(0);
    }
    return _min * T(0.5) + _max * T(0.5);
}

template <typename T>
inline Vector<3, T> BoundingBox<T>::getSize() const {
    if (!isValid()) {
        return Vector<3, T>(0);
    }
    return _max - _min;
}

template <typename T>
inline Vector<3, T> BoundingBox<T>::getHalfExtent() const {
    if (!isValid()) {
        return Vector<3, T>(0);
    }
    return _max * T(0.5) - _min * T(0.5);
}

template <typename T>
inline void BoundingBox<T>::expand(const Vector<3, T>& point) {
    if (!std::isfinite(point.x()) || !std::isfinite(point.y()) || !std::isfinite(point.z())) {
        return;
    }
    for (uint8_t i = 0; i < 3; ++i) {
        _min(i) = (std::min)(_min(i), point(i));
        _max(i) = (std::max)(_max(i), point(i));
    }
}

template <typename T>
inline void BoundingBox<T>::merge(const BoundingBox& other) {
    if (other.isValid()) {
        expand(other._min);
        expand(other._max);
    }
}

template <typename T>
inline bool BoundingBox<T>::contains(const Vector<3, T>& point) const {
    for (uint8_t i = 0; i < 3; ++i) {
        if (!(point(i) >= _min(i) && point(i) <= _max(i))) {
            return false;
        }
    }
    return true;
}

template <typename T>
inline bool BoundingBox<T>::intersects(const BoundingBox& other) const {
    for (uint8_t i = 0; i < 3; ++i) {
        if (_max(i) < other._min(i) || _min(i) > other._max(i)) {
            return false;
        }
    }
    return true;
}

template <typename T>
inline BoundingBox<T> BoundingBox<T>::transformed(const Matrix<4, 4, T>& transform) const {
    if (!isValid()) {
        return {};
    }

    // Project each interval directly to avoid rounding the bounds through a center and radius.
    Vector<3, T> min(0);
    Vector<3, T> max(0);
    for (uint8_t row = 0; row < 3; ++row) {
        for (uint8_t col = 0; col < 3; ++col) {
            const T a = transform(row, col) * _min(col);
            const T b = transform(row, col) * _max(col);
            min(row) += (std::min)(a, b);
            max(row) += (std::max)(a, b);
        }
        min(row) += transform(row, 3);
        max(row) += transform(row, 3);
    }
    return {min, max};
}
