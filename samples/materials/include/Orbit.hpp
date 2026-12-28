#pragma once

#include <algorithm>
#include <cmath>
#include <lug/Math/Geometry/Trigonometry.hpp>
#include <lug/Math/Vector.hpp>

namespace materials {

// Y is up. At zero azimuth the camera looks down -Z, just like the grid.
struct Orbit {
    float azimuth{0.f};
    float elevation{0.f};
    float distance{3.4f};
    float speed{20.f};

    void advance(float seconds) {
        azimuth = std::fmod(azimuth + speed * seconds, 360.f);
    }

    lug::Math::Vec3f position(float aspect) const {
        const float yaw = lug::Math::Geometry::radians(azimuth);
        const float pitch = lug::Math::Geometry::radians(elevation);
        const float radius = distance / std::min(1.f, aspect);
        const float horizontal = radius * std::cos(pitch);
        return {horizontal * std::sin(yaw), radius * std::sin(pitch), horizontal * std::cos(yaw)};
    }
};

} // namespace materials
