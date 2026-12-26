#pragma once

#include <algorithm>
#include <cmath>
#include <lug/Graphics/Render/View.hpp>
#include <lug/Math/Geometry/BoundingBox.hpp>

namespace bounds {

using Viewport = lug::Graphics::Render::View::Viewport;

// Clip the segment in homogeneous space before dividing by w. Keep the
// interval that satisfies -w <= x,y <= w and 0 <= z <= w (Vulkan).
inline bool projectSegment(const lug::Math::Vec4f& a, const lug::Math::Vec4f& b,
                           const Viewport& viewport, lug::Math::Vec2f& start, lug::Math::Vec2f& end) {
    double first = 0.0;
    double last = 1.0;
    const auto clip = [&](double from, double to) {
        if (!std::isfinite(from) || !std::isfinite(to) || (from < 0 && to < 0)) {
            return false;
        }
        if (from < 0) {
            first = (std::max)(first, from / (from - to));
        } else if (to < 0) {
            last = (std::min)(last, from / (from - to));
        }
        return first < last;
    };

    const double aw = a.w();
    const double bw = b.w();
    if (!clip(a.z(), b.z()) || !clip(aw - a.z(), bw - b.z()) ||
        !clip(aw + a.x(), bw + b.x()) || !clip(aw - a.x(), bw - b.x()) ||
        !clip(aw + a.y(), bw + b.y()) || !clip(aw - a.y(), bw - b.y())) {
        return false;
    }

    const auto toPixel = [&](double t, lug::Math::Vec2f& point) {
        const double w = (1 - t) * aw + t * bw;
        if (w <= 0) {
            return false;
        }
        const double x = ((1 - t) * a.x() + t * b.x()) / w;
        const double y = ((1 - t) * a.y() + t * b.y()) / w;
        // Match the Y inversion in forward/shader.vert.
        point.x() = viewport.offset.x + static_cast<float>((1 + x) * 0.5 * viewport.extent.width);
        point.y() = viewport.offset.y + static_cast<float>((1 - y) * 0.5 * viewport.extent.height);
        return std::isfinite(point.x()) && std::isfinite(point.y());
    };

    return toPixel(first, start) && toPixel(last, end) && (start.x() != end.x() || start.y() != end.y());
}

template <typename DrawLine>
int projectBox(const lug::Math::Geometry::BoundingBoxf& box, const lug::Math::Mat4x4f& viewProjection,
               const Viewport& viewport, DrawLine drawLine) {
    if (!box.isValid() || viewport.extent.width <= 0 || viewport.extent.height <= 0) {
        return 0;
    }

    const auto& lo = box.getMin();
    const auto& hi = box.getMax();
    lug::Math::Vec4f corners[8];
    for (int i = 0; i < 8; ++i) {
        corners[i] = viewProjection * lug::Math::Vec4f{
            (i & 1) ? hi.x() : lo.x(), (i & 2) ? hi.y() : lo.y(), (i & 4) ? hi.z() : lo.z(), 1.f
        };
    }

    // Each bit selects an axis. Skip duplicate corners of flat boxes.
    const int flat = (lo.x() == hi.x() ? 1 : 0) | (lo.y() == hi.y() ? 2 : 0) | (lo.z() == hi.z() ? 4 : 0);
    int count = 0;
    for (int i = 0; i < 8; ++i) {
        if (i & flat) {
            continue;
        }
        for (int axis : {1, 2, 4}) {
            lug::Math::Vec2f a, b;
            if (!((i | flat) & axis) && projectSegment(corners[i], corners[i | axis], viewport, a, b)) {
                drawLine(a, b);
                ++count;
            }
        }
    }
    return count;
}

// The frozen clip volume is a box with depth in [0, 1]. Transform its
// homogeneous corners into the live camera before clipping the twelve edges.
template <typename DrawLine>
int projectFrustum(const lug::Math::Mat4x4f& frozenInverseViewProjection,
                   const lug::Math::Mat4x4f& viewProjection, const Viewport& viewport, DrawLine drawLine) {
    const lug::Math::Geometry::BoundingBoxf clipVolume{{-1, -1, 0}, {1, 1, 1}};
    return projectBox(clipVolume, viewProjection * frozenInverseViewProjection, viewport, drawLine);
}

} // bounds
