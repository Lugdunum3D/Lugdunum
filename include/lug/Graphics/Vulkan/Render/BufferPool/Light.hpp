#pragma once

#include <vector>
#include <lug/Graphics/Vulkan/Render/BufferPool/BufferPool.hpp>
#include <lug/Graphics/Vulkan/Render/BufferPool/LightData.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

namespace API {
class CommandBuffer;
} // API

namespace Render {
namespace BufferPool {

class LUG_GRAPHICS_API Shadow : public BufferPool<10, sizeof(ShadowData)> {
public:
    explicit Shadow(Renderer& renderer);
    const SubBuffer* allocate(const API::CommandBuffer& commands,
                              const ::lug::Graphics::Render::DirectionalShadowCascades& cascades,
                              int32_t lightIndex, ::lug::Graphics::Render::ShadowFilter filter,
                              ::lug::Graphics::Render::ShadowDebugMode debugMode);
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
