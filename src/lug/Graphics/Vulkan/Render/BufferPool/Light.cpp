#include <lug/Graphics/Vulkan/Render/BufferPool/Light.hpp>

#include <cstring>
#include <type_traits>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace BufferPool {

Light::Light(Renderer& renderer) : BufferPool(renderer, {
    renderer.getDevice().getQueue("queue_graphics")->getQueueFamily()->getIdx(),
    renderer.getDevice().getQueue("queue_transfer")->getQueueFamily()->getIdx()
}) {}

const SubBuffer* Light::allocate(const API::CommandBuffer& cmdBuffer, const Data* lights, uint32_t count) {
    if (!lights || !count || count > LightsPerBatch) {
        return nullptr;
    }

    // Compare the exact uploaded bytes, excluding the std140 padding between lights.
    static_assert(std::is_trivially_copyable<Data>::value && sizeof(Data) == 16 * sizeof(float) + sizeof(uint32_t),
                  "Light data must be tightly packed");
    size_t slot = 0;
    for (const auto& entry : _subBuffersInUse) {
        const auto& previous = _batches[entry.first];
        if (previous.size() == count && std::memcmp(previous.data(), lights, count * sizeof(Data)) == 0) {
            // Acquire another reference to this immutable batch, including across views.
            return std::get<1>(BufferPool::allocate(entry.first, false));
        }
        // The pool map is ordered. Keep the first unused key for a new batch.
        if (entry.first == slot) {
            ++slot;
        }
    }

    const auto* buffer = std::get<1>(BufferPool::allocate(slot, false));
    if (!buffer) {
        return nullptr;
    }
    if (slot == _batches.size()) {
        _batches.emplace_back();
    }
    _batches[slot].assign(lights, lights + count);

    constexpr auto stride = ::lug::Graphics::Render::Light::strideShader;
    for (uint32_t i = 0; i < count; ++i) {
        cmdBuffer.updateBuffer(*buffer->getBuffer(), &lights[i], sizeof(Data), buffer->getOffset() + stride * i);
    }
    cmdBuffer.updateBuffer(*buffer->getBuffer(), &count, sizeof(count), buffer->getOffset() + stride * LightsPerBatch);
    return buffer;
}

} // BufferPool
} // Render
} // Vulkan
} // Graphics
} // lug
