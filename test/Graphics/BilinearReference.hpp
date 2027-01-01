#pragma once

#include <cmath>
#include <cstdint>

namespace pbr {

struct LinearTaps {
    uint32_t first;
    uint32_t second;
    double weight;
};

// Map a view-local pixel center to texel space. Clamp both neighbors at the image edges.
inline LinearTaps linearTaps(uint32_t pixel, uint32_t source, uint32_t destination) {
    const double position = (pixel + 0.5) * source / destination - 0.5;
    if (position <= 0.) return {0, 0, 0.};
    if (position >= source - 1) return {source - 1, source - 1, 0.};
    const auto first = static_cast<uint32_t>(std::floor(position));
    return {first, first + 1, position - first};
}

inline double bilinear(double topLeft, double topRight, double bottomLeft, double bottomRight, double x, double y) {
    const double top = topLeft + x * (topRight - topLeft);
    const double bottom = bottomLeft + x * (bottomRight - bottomLeft);
    return top + y * (bottom - top);
}

} // namespace pbr
