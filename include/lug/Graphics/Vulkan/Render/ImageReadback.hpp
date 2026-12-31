#pragma once

#include <array>
#include <vector>

#include <lug/Graphics/Vulkan/API/Buffer.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

namespace API {
class CommandBuffer;
class Device;
class Fence;
class Image;
} // API

namespace Render {

/// One outstanding copy per instance. The device must outlive the readback.
class LUG_GRAPHICS_API ImageReadback {
public:
    struct Access {
        VkPipelineStageFlags stages;
        VkAccessFlags access;
    };

    struct LUG_GRAPHICS_API Pixels {
        VkFormat format{VK_FORMAT_UNDEFINED};
        uint32_t width{0};
        uint32_t height{0};
        // Native texels, tightly packed, starting at image offset (0, 0).
        // format describes storage, not a sampled view. sRGB bytes stay encoded, including in rgba().
        std::vector<uint8_t> bytes;

        // Decode a single texel without exposure, clamping or a transfer function.
        bool rgba(uint32_t x, uint32_t y, std::array<float, 4>& color) const;
    };

    explicit ImageReadback(const API::Device& device);
    ImageReadback(const ImageReadback&) = delete;
    ImageReadback& operator=(const ImageReadback&) = delete;
    ~ImageReadback();

    static bool supports(const API::Image& image);

    // Outside a render pass, on the same queue as both accesses. Restores layout.
    // One mip, layer 0 of a resolved color image with TRANSFER_SRC usage.
    bool record(const API::CommandBuffer& commands, const API::Image& image,
                VkImageLayout layout, Access producer, Access consumer, uint32_t mipLevel = 0);

    // Call after successful submission. Keep this fence alive and do not reset
    // it until tryRead succeeds or discard returns.
    void submitted(const API::Fence& fence);
    VkResult tryRead(Pixels& pixels);

    // Cancel an unsubmitted recording or wait for this copy alone before reuse.
    void discard();

private:
    bool reserve(size_t bytes);

    const API::Device& _device;
    API::DeviceMemory _memory;
    API::Buffer _buffer;
    size_t _capacity{0};

    const API::Fence* _fence{nullptr};
    VkFormat _format{VK_FORMAT_UNDEFINED};
    uint32_t _width{0};
    uint32_t _height{0};
    size_t _size{0};
};

} // Render
} // Vulkan
} // Graphics
} // lug
