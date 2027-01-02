#include <lug/Graphics/Vulkan/Render/ImageReadback.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include <lug/Graphics/Vulkan/API/Builder/Buffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/Device.hpp>
#include <lug/Graphics/Vulkan/API/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Image.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

namespace {

size_t texelSize(VkFormat format) {
    switch (format) {
        case VK_FORMAT_R16G16_SFLOAT:
        case VK_FORMAT_R8G8B8A8_SRGB:
        case VK_FORMAT_R8G8B8A8_UNORM:
        case VK_FORMAT_B8G8R8A8_UNORM:
            return 4;
        case VK_FORMAT_R16G16B16A16_SFLOAT:
            return 8;
        default:
            return 0;
    }
}

// Decode binary16 values only for the requested pixel. memcpy avoids alignment
// and aliasing requirements on the byte vector.
float decodeHalf(const uint8_t* bytes) {
    uint16_t bits;
    std::memcpy(&bits, bytes, sizeof(bits));
    const int exponent = (bits >> 10) & 31;
    const int fraction = bits & 1023;
    float value;
    if (exponent == 31) {
        value = fraction ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
    } else if (exponent == 0) {
        value = std::ldexp(static_cast<float>(fraction), -24);
    } else {
        value = std::ldexp(static_cast<float>(1024 + fraction), exponent - 25);
    }
    return bits & 0x8000 ? -value : value;
}

} // namespace

bool ImageReadback::Pixels::rgba(uint32_t x, uint32_t y, std::array<float, 4>& color) const {
    const size_t stride = texelSize(format);
    const uint64_t index = static_cast<uint64_t>(y) * width + x;
    if (x >= width || y >= height || !stride || index >= bytes.size() / stride) {
        return false;
    }

    const auto* pixel = bytes.data() + static_cast<size_t>(index) * stride;
    if (format == VK_FORMAT_R16G16_SFLOAT) {
        color = {{decodeHalf(pixel), decodeHalf(pixel + 2), 0.f, 1.f}};
    } else if (format == VK_FORMAT_R16G16B16A16_SFLOAT) {
        for (size_t i = 0; i < color.size(); ++i) {
            color[i] = decodeHalf(pixel + 2 * i);
        }
    } else {
        const bool bgra = format == VK_FORMAT_B8G8R8A8_UNORM;
        color = {{pixel[bgra ? 2 : 0] / 255.f, pixel[1] / 255.f, pixel[bgra ? 0 : 2] / 255.f, pixel[3] / 255.f}};
    }
    return true;
}

ImageReadback::ImageReadback(const API::Device& device) : _device{device} {}

ImageReadback::~ImageReadback() {
    discard();
}

bool ImageReadback::reserve(size_t bytes) {
    if (bytes <= _capacity) {
        return true;
    }
    _capacity = 0;
    _buffer.destroy();
    _memory.destroy();

    API::Builder::Buffer buffer{_device};
    buffer.setUsage(VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    buffer.setSize(bytes);
    if (!buffer.build(_buffer)) {
        return false;
    }

    // CPU reads benefit from cached memory. A dedicated allocation lets us
    // invalidate the entire mapped range even on non-coherent heaps.
    API::Builder::DeviceMemory memory{_device};
    const auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    if (API::Builder::DeviceMemory::findMemoryType(_device, _buffer.getRequirements().memoryTypeBits, flags) != UINT32_MAX) {
        memory.setMemoryFlags(flags);
    }
    if (!memory.addBuffer(_buffer) || !memory.build(_memory)) {
        return false;
    }
    _capacity = bytes;
    return true;
}

bool ImageReadback::supports(const API::Image& image) {
    return static_cast<VkImage>(image) && (image.getDeviceMemory() || image.isSwapchainImage()) &&
           (image.getUsage() & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) && image.getSampleCount() == VK_SAMPLE_COUNT_1_BIT &&
           texelSize(image.getFormat()) != 0;
}

bool ImageReadback::record(const API::CommandBuffer& commands, const API::Image& image,
                           VkImageLayout layout, Access producer, Access consumer, uint32_t mipLevel) {
    if (mipLevel >= image.getMipLevels()) return false;
    auto extent = image.getExtent();
    if (mipLevel != 0) {
        extent.width = std::max(1u, extent.width >> mipLevel);
        extent.height = std::max(1u, extent.height >> mipLevel);
    }
    const size_t stride = texelSize(image.getFormat());
    const uint64_t count = static_cast<uint64_t>(extent.width) * extent.height;
    if (_size || !supports(image) || !count || count > SIZE_MAX / stride ||
        !static_cast<VkCommandBuffer>(commands) || commands.getCommandPool()->getDevice() != &_device ||
        !producer.stages || !consumer.stages || layout == VK_IMAGE_LAYOUT_UNDEFINED || layout == VK_IMAGE_LAYOUT_PREINITIALIZED) {
        return false;
    }
    const size_t size = static_cast<size_t>(count) * stride;
    if (!reserve(size)) {
        return false;
    }

    API::CommandBuffer::CmdPipelineBarrier barrier;
    barrier.imageMemoryBarriers.resize(1);
    auto& transition = barrier.imageMemoryBarriers.front();
    transition.image = &image;
    transition.subresourceRange.baseMipLevel = mipLevel;
    transition.oldLayout = layout;
    transition.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    transition.srcAccessMask = producer.access;
    transition.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    commands.pipelineBarrier(barrier, 0, producer.stages, VK_PIPELINE_STAGE_TRANSFER_BIT);

    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mipLevel, 0, 1};
    copy.imageExtent = {extent.width, extent.height, 1};
    vkCmdCopyImageToBuffer(static_cast<VkCommandBuffer>(commands), static_cast<VkImage>(image),
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, static_cast<VkBuffer>(_buffer), 1, &copy);

    transition.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    transition.newLayout = layout;
    transition.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    transition.dstAccessMask = consumer.access;
    barrier.bufferMemoryBarriers.resize(1);
    auto& host = barrier.bufferMemoryBarriers.front();
    host.buffer = &_buffer;
    host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    commands.pipelineBarrier(barrier, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, consumer.stages | VK_PIPELINE_STAGE_HOST_BIT);

    _format = image.getFormat();
    _width = extent.width;
    _height = extent.height;
    _size = size;
    return true;
}

void ImageReadback::submitted(const API::Fence& fence) {
    if (_size && !_fence) {
        _fence = &fence;
    }
}

VkResult ImageReadback::tryRead(Pixels& pixels) {
    if (!_fence) {
        return VK_NOT_READY;
    }
    const auto status = _fence->getStatus();
    if (status != VK_SUCCESS) {
        return status;
    }

    // Allocate before mapping so a failed allocation cannot leave the memory mapped.
    pixels.bytes.reserve(_size);
    const void* mapped = _memory.map();
    if (!mapped) {
        return VK_ERROR_MEMORY_MAP_FAILED;
    }
    const VkMappedMemoryRange range{
        VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, nullptr, static_cast<VkDeviceMemory>(_memory), 0, VK_WHOLE_SIZE
    };
    const auto result = vkInvalidateMappedMemoryRanges(static_cast<VkDevice>(_device), 1, &range);
    if (result == VK_SUCCESS) {
        pixels.bytes.resize(_size);
        std::memcpy(pixels.bytes.data(), mapped, _size);
        pixels.format = _format;
        pixels.width = _width;
        pixels.height = _height;
        _fence = nullptr;
        _size = 0;
    }
    _memory.unmap();
    return result;
}

void ImageReadback::discard() {
    if (_fence) {
        _fence->wait();
        _fence = nullptr;
    }
    _size = 0;
}

} // Render
} // Vulkan
} // Graphics
} // lug
