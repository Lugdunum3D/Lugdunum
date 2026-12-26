#pragma once

#include <algorithm>
#include <cstdint>
#include <lug/Math/Vector.hpp>

// Coordinates start in the top-left, as in the sampled Vulkan image.
class ShadowMapViewport {
public:
    int zoom() const { return _zoom; }
    float span() const { return 1.f / _zoom; }
    const lug::Math::Vec2f& origin() const { return _origin; }

    void setZoom(int zoom) {
        if (zoom != 1 && zoom != 2 && zoom != 4) {
            return;
        }
        const float oldSpan = span();
        _zoom = zoom;
        const float shift = (oldSpan - span()) * 0.5f;
        moveTo(_origin.x() + shift, _origin.y() + shift);
    }

    // Drag distances are fractions of the visible image, independent of its pixel size.
    void drag(float dx, float dy) {
        moveTo(_origin.x() - dx * span(), _origin.y() - dy * span());
    }

    lug::Math::Vec2i texel(float x, float y, uint32_t resolution) const {
        const auto index = [this, resolution](float origin, float fraction) {
            const float uv = origin + fraction * span();
            return std::max(0, std::min(static_cast<int>(resolution) - 1, static_cast<int>(uv * resolution)));
        };
        return {index(_origin.x(), x), index(_origin.y(), y)};
    }

private:
    void moveTo(float x, float y) {
        const float limit = 1.f - span();
        _origin = {std::max(0.f, std::min(x, limit)), std::max(0.f, std::min(y, limit))};
    }

    int _zoom{1};
    lug::Math::Vec2f _origin{0.f, 0.f};
};
