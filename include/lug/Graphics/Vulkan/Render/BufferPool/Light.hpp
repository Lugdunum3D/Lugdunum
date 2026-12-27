#pragma once

#include <cstddef>
#include <vector>
#include <lug/Math/Matrix.hpp>
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/Vulkan/Render/BufferPool/BufferPool.hpp>

namespace lug {
namespace Graphics {

namespace Render {
struct ShadowCascade;
} // Render

namespace Vulkan {

namespace API {
class CommandBuffer;
} // API

namespace Render {
namespace BufferPool {

// Matches lightDataBlock in forward/shader.frag.
constexpr uint32_t LightsPerBatch = 50;

// std140 shadowBlock in forward/shader.frag. The matrix belongs to the view, not Light::Data.
struct ShadowData {
    Math::Mat4x4f lightViewProjection{Math::Mat4x4f::identity()};
    int32_t lightIndex{-1};
    float splitNear{0.f};
    float splitFar{0.f};
    float depthBias{0.f};
    uint32_t filterMode{0};
    uint32_t padding[3]{};
};
static_assert(offsetof(ShadowData, lightIndex) == 64 && offsetof(ShadowData, filterMode) == 80 &&
              sizeof(ShadowData) == 96, "Shadow UBO layout mismatch");

class LUG_GRAPHICS_API Shadow : public BufferPool<10, sizeof(ShadowData)> {
public:
    explicit Shadow(Renderer& renderer);
    const SubBuffer* allocate(const API::CommandBuffer& commands, const ::lug::Graphics::Render::ShadowCascade& cascade,
                              int32_t lightIndex, ::lug::Graphics::Render::ShadowFilter filter);
};

class LUG_GRAPHICS_API Light : public BufferPool<10, ::lug::Graphics::Render::Light::strideShader * LightsPerBatch + sizeof(uint32_t)> {
    using Data = ::lug::Graphics::Render::Light::Data;

public:
    Light(Renderer& renderer);

    Light(const Light&) = delete;
    Light(Light&&) = delete;

    Light& operator=(const Light&) = delete;
    Light& operator=(Light&&) = delete;

    ~Light() = default;

    const SubBuffer* allocate(const API::CommandBuffer& cmdBuffer, const Data* lights, uint32_t count);

private:
    // One CPU copy per live pool slot. Reuse storage as old frames retire.
    std::vector<std::vector<Data>> _batches;
};

} // BufferPool
} // Render
} // Vulkan
} // Graphics
} // lug
