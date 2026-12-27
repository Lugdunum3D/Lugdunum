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

// Matches lightDataBlock in forward/shader.frag.
constexpr uint32_t LightsPerBatch = 50;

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
                                          int32_t lightIndex, ::lug::Graphics::Render::ShadowFilter filter,
                                          ::lug::Graphics::Render::ShadowDebugMode debugMode =
                                              ::lug::Graphics::Render::ShadowDebugMode::Normal,
                                          bool blendEnabled = true);

} // BufferPool
} // Render
} // Vulkan
} // Graphics
} // lug
