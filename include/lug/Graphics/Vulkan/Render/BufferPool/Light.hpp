#pragma once

#include <memory>
#include <vector>
#include <lug/Graphics/Vulkan/API/Buffer.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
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
    const SubBuffer* allocate(const API::CommandBuffer& commands, const ShadowData& data);
};

// Owned by a single Forward view and swapchain image. Keep the allocation
// at a stable address because API::Buffer retains a pointer to its memory.
class LightBuffer {
public:
    static std::unique_ptr<LightBuffer> create(Renderer& renderer, size_t count);
    ~LightBuffer();

    bool fits(size_t count) const { return count <= _capacity; }
    void write(const std::vector<::lug::Graphics::Render::Light::Data>& lights);
    VkDescriptorBufferInfo descriptor() const;

private:
    API::DeviceMemory _memory;
    API::Buffer _buffer;
    unsigned char* _mapped{nullptr};
    uint32_t _capacity{0};
};

} // BufferPool
} // Render
} // Vulkan
} // Graphics
} // lug
