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
struct LightGrid;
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
    static std::unique_ptr<LightBuffer> create(Renderer& renderer, size_t count, size_t maskWords,
                                               const LightBuffer* previous);
    ~LightBuffer();

    bool fits(size_t count, size_t maskWords) const { return count <= _capacity && maskWords <= _maskCapacity; }
    void write(const std::vector<::lug::Graphics::Render::Light::Data>& lights, const LightGrid& grid);
    VkDescriptorBufferInfo descriptor() const;
    VkDescriptorBufferInfo gridDescriptor() const;

private:
    API::DeviceMemory _memory;
    API::Buffer _buffer;
    unsigned char* _mapped{nullptr};
    uint32_t _capacity{0};
    VkDeviceSize _gridOffset{0};
    size_t _maskCapacity{0};
};

} // BufferPool
} // Render
} // Vulkan
} // Graphics
} // lug
