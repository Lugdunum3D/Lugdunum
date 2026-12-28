#pragma once

#include "Orbit.hpp"
#include "RustedIron.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace materials {
namespace scene {

// Inputs shared by the interactive sample and its CPU reference tests.
constexpr std::uint16_t width = 1280;
constexpr std::uint16_t height = 720;
constexpr bool bloomEnabled = false;
constexpr unsigned initialMaps = RustedIron::All;

constexpr int gridSide = 7;
constexpr float spacing = 2.5f;
constexpr float fovY = 45.f;
constexpr float nearPlane = 0.1f;

inline lug::Math::Vec3f eye(bool textured, const Orbit& orbit, float aspect) {
    return textured ? orbit.position(aspect) : lug::Math::Vec3f{0.f, 0.f, 25.f / std::min(1.f, aspect)};
}

inline lug::Math::Vec3f clearColor() {
    return {0.012f, 0.016f, 0.024f};
}

inline lug::Math::Vec4f lightColor() {
    return {300.f, 300.f, 300.f, 1.f};
}

inline std::array<lug::Math::Vec3f, 4> lightPositions() {
    return {{{-10.f, -10.f, 10.f}, {-10.f, 10.f, 10.f}, {10.f, -10.f, 10.f}, {10.f, 10.f, 10.f}}};
}

} // namespace scene
} // namespace materials
