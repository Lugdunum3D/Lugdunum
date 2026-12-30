#pragma once

#include <array>
#include <cstddef>
#include <type_traits>
#include <cstdint>
#include <lug/Math/Matrix.hpp>
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/Render/ShadowCascade.hpp>

namespace lug {
namespace Graphics {

namespace Vulkan {
namespace Render {
namespace BufferPool {

// std430 lightDataBlock. The first light starts at the next 16-byte boundary.
struct alignas(16) LightHeader {
    uint32_t count;
    uint32_t padding[3]{};
};

struct alignas(16) PackedLight {
    float position[3], distance;
    float color[3], falloffExponent;
    float direction[3], falloffAngle;
    float constantAttenuation, linearAttenuation, quadraticAttenuation;
    uint32_t type;
};
static_assert(sizeof(LightHeader) == 16 && sizeof(PackedLight) == 64 &&
              offsetof(PackedLight, distance) == 12 && offsetof(PackedLight, color) == 16 &&
              offsetof(PackedLight, falloffExponent) == 28 && offsetof(PackedLight, direction) == 32 &&
              offsetof(PackedLight, falloffAngle) == 44 && offsetof(PackedLight, constantAttenuation) == 48 &&
              offsetof(PackedLight, type) == 60, "Forward light SSBO layout mismatch");

inline PackedLight packLight(const ::lug::Graphics::Render::Light::Data& light) {
    return {{light.position.x(), light.position.y(), light.position.z()}, light.distance,
            {light.color.r(), light.color.g(), light.color.b()}, light.falloffExponent,
            {light.direction.x(), light.direction.y(), light.direction.z()}, light.falloffAngle,
            light.constantAttenuation, light.linearAttenuation, light.quadraticAttenuation, light.type};
}

// Zero means the requested list cannot be represented. Keep one valid slot
// even for an empty scene and clamp only the spare capacity, never the count.
inline uint32_t lightCapacity(size_t count, uint32_t maxRange) {
    if (maxRange < sizeof(LightHeader) + sizeof(PackedLight)) return 0;
    const auto limit = (maxRange - sizeof(LightHeader)) / sizeof(PackedLight);
    if (count > limit) return 0;
    const auto desired = count ? count + count / 2 : 1;
    return static_cast<uint32_t>(desired < limit ? desired : limit);
}

// std140 shadowBlock in forward/shader.frag. Each group of four scalars is one GLSL vec4.
struct alignas(16) ShadowData {
    std::array<Math::Mat4x4f, ::lug::Graphics::Render::MaxShadowCascades> lightViewProjection{};
    std::array<float, ::lug::Graphics::Render::MaxShadowCascades> splitFar{};
    std::array<float, ::lug::Graphics::Render::MaxShadowCascades> blendStart{};
    std::array<float, ::lug::Graphics::Render::MaxShadowCascades> depthBias{};
    int32_t lightIndex{-1};
    uint32_t cascadeCount{0};
    uint32_t filterMode{0};
    float splitNear{0.f};
    uint32_t debugMode{0};
    std::array<uint32_t, 3> padding{};
};
static_assert(std::is_standard_layout<ShadowData>::value && std::is_trivially_copyable<ShadowData>::value,
              "Shadow UBO must be directly uploadable");
static_assert(offsetof(ShadowData, lightViewProjection) == 0 && sizeof(Math::Mat4x4f) == 64 &&
              offsetof(ShadowData, splitFar) == 256 && offsetof(ShadowData, blendStart) == 272 &&
              offsetof(ShadowData, depthBias) == 288 && offsetof(ShadowData, lightIndex) == 304 &&
              offsetof(ShadowData, cascadeCount) == 308 && offsetof(ShadowData, filterMode) == 312 &&
              offsetof(ShadowData, splitNear) == 316 &&
              offsetof(ShadowData, debugMode) == 320 && sizeof(ShadowData) == 336, "Shadow UBO layout mismatch");

LUG_GRAPHICS_API ShadowData makeShadowData(const ::lug::Graphics::Render::DirectionalShadowCascades& cascades,
                                          int32_t lightIndex, size_t lightCount, ::lug::Graphics::Render::ShadowFilter filter,
                                          ::lug::Graphics::Render::ShadowDebugMode debugMode =
                                              ::lug::Graphics::Render::ShadowDebugMode::Normal,
                                          bool blendEnabled = true);

} // BufferPool
} // Render
} // Vulkan
} // Graphics
} // lug
