#include <lug/Graphics/Vulkan/Render/BufferPool/Light.hpp>

#include <algorithm>
#include <cassert>
#include <lug/Graphics/Vulkan/Render/LightGrid.hpp>
#include <cstring>
#include <lug/Graphics/Vulkan/API/Builder/Buffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DeviceMemory.hpp>
#include <lug/Graphics/Render/ShadowCascade.hpp>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace BufferPool {

Shadow::Shadow(Renderer& renderer) : BufferPool(renderer, {
    renderer.getDevice().getQueue("queue_graphics")->getQueueFamily()->getIdx(),
    renderer.getDevice().getQueue("queue_transfer")->getQueueFamily()->getIdx()
}) {}

ShadowData makeShadowData(const ::lug::Graphics::Render::DirectionalShadowCascades& cascades,
                          int32_t lightIndex, size_t lightCount, ::lug::Graphics::Render::ShadowFilter filter,
                          ::lug::Graphics::Render::ShadowDebugMode debugMode, bool blendEnabled) {
    const auto count = cascades.layout.count;
    if (lightIndex < 0 || static_cast<size_t>(lightIndex) >= lightCount ||
        !count || count > cascades.layers.size() ||
        cascades.error != ::lug::Graphics::Render::DirectionalShadowCascades::Error::None) {
        return {};
    }

    ShadowData data;
    data.lightIndex = lightIndex;
    data.debugMode = static_cast<uint32_t>(debugMode);
    data.cascadeCount = count;
    data.filterMode = static_cast<uint32_t>(filter);
    data.splitNear = cascades.layout.intervals[0].nearDepth;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& layer = cascades.layers[i];
        if (!layer.isValid() || !layer.mapResolution) {
            return {};
        }
        // Selection uses the logical splits. The fitted projection also covers the incoming blend band.
        data.lightViewProjection[i] = layer.projection * layer.view;
        data.splitFar[i] = cascades.layout.intervals[i].farDepth;
        // An empty sampling band skips the second PCF lookup without refitting either map.
        data.blendStart[i] = blendEnabled ? cascades.layout.intervals[i].blendStart : data.splitFar[i];
        data.depthBias[i] = layer.getNormalizedDepthBias();
    }
    return data;
}

const SubBuffer* Shadow::allocate(const API::CommandBuffer& commands, const ShadowData& data) {
    // All views without shadow sampling share immutable data. Never overwrite another view's in-flight projection.
    const bool enabled = data.lightIndex >= 0;
    const auto slot = BufferPool::allocate(enabled ? 1 : 0, enabled);
    const auto* buffer = std::get<1>(slot);
    if (buffer && std::get<0>(slot)) {
        commands.updateBuffer(*buffer->getBuffer(), &data, sizeof(data), buffer->getOffset());
    }
    return buffer;
}

std::unique_ptr<LightBuffer> LightBuffer::create(Renderer& renderer, size_t count, size_t maskWords,
                                                 const LightBuffer* previous) {
    auto& device = renderer.getDevice();
    const auto& limits = renderer.getPhysicalDeviceInfo()->properties.limits;
    const auto limit = limits.maxStorageBufferRange;
    const auto capacity = lightCapacity(count, limit);
    if (!capacity) {
        LUG_LOG.error("Forward: {} lights exceed maxStorageBufferRange ({} bytes)", count, limit);
        return nullptr;
    }

    auto result = std::make_unique<LightBuffer>();
    // The list and the grid can grow on different frames. Retain the other
    // high-water mark when toggling selection or changing the viewport.
    result->_capacity = previous ? std::max(capacity, previous->_capacity) : capacity;
    API::Builder::Buffer buffer{device};
    buffer.setQueueFamilyIndices({device.getQueue("queue_graphics")->getQueueFamily()->getIdx()});
    // Two independent descriptor ranges, one mapping and one lifetime. Keep a
    // valid grid header even for an empty view or the exhaustive path.
    const VkDeviceSize bytes = sizeof(LightHeader) + sizeof(PackedLight) * result->_capacity;
    const auto alignment = limits.minStorageBufferOffsetAlignment;
    result->_gridOffset = (bytes + alignment - 1) & ~(alignment - 1);
    const size_t maskLimit = (limit - sizeof(LightGrid::Header)) / sizeof(uint32_t);
    if (maskWords > maskLimit) return nullptr;
    result->_maskCapacity = std::min(maskLimit, maskWords + maskWords / 2);
    if (previous) result->_maskCapacity = std::max(result->_maskCapacity, previous->_maskCapacity);
    buffer.setSize(result->_gridOffset + sizeof(LightGrid::Header) + result->_maskCapacity * sizeof(uint32_t));
    buffer.setUsage(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    API::Builder::DeviceMemory memory{device};
    if (!buffer.build(result->_buffer) || !memory.addBuffer(result->_buffer)) {
        return nullptr;
    }

    constexpr auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    constexpr auto local = host | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    const auto bits = result->_buffer.getRequirements().memoryTypeBits;
    const bool preferLocal = memory.findMemoryType(device, bits, local) != UINT32_MAX;
    memory.setMemoryFlags(preferLocal ? local : host);
    VkResult status{};
    if (!memory.build(result->_memory, &status)) {
        // A small host-visible device heap can fill up even with host memory
        // available. Retry allocation only, never a failed bind or device loss.
        if (!preferLocal || status != VK_ERROR_OUT_OF_DEVICE_MEMORY || static_cast<VkDeviceMemory>(result->_memory)) {
            return nullptr;
        }
        memory.excludeMemoryFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        memory.setMemoryFlags(host);
        if (!memory.build(result->_memory)) {
            return nullptr;
        }
    }
    result->_mapped = static_cast<unsigned char*>(result->_memory.mapBuffer(result->_buffer));
    if (!result->_mapped) {
        return nullptr;
    }
    return result;
}

LightBuffer::~LightBuffer() {
    if (_mapped) _memory.unmap();
}

VkDescriptorBufferInfo LightBuffer::descriptor() const {
    return {static_cast<VkBuffer>(_buffer), 0, sizeof(LightHeader) + sizeof(PackedLight) * _capacity};
}

VkDescriptorBufferInfo LightBuffer::gridDescriptor() const {
    return {static_cast<VkBuffer>(_buffer), _gridOffset, sizeof(LightGrid::Header) + _maskCapacity * sizeof(uint32_t)};
}

void LightBuffer::write(const std::vector<::lug::Graphics::Render::Light::Data>& lights, const LightGrid& grid) {
    assert(_mapped && fits(lights.size(), grid.masks.size()));
    const LightHeader header{static_cast<uint32_t>(lights.size())};
    std::memcpy(_mapped, &header, sizeof(header));
    auto* dst = _mapped + sizeof(header);
    for (const auto& light : lights) {
        const auto packed = packLight(light);
        std::memcpy(dst, &packed, sizeof(packed));
        dst += sizeof(packed);
    }
    std::memcpy(_mapped + _gridOffset, &grid.header, sizeof(grid.header));
    if (!grid.masks.empty()) {
        std::memcpy(_mapped + _gridOffset + sizeof(grid.header), grid.masks.data(), grid.masks.size() * sizeof(uint32_t));
    }
}

} // BufferPool
} // Render
} // Vulkan
} // Graphics
} // lug
