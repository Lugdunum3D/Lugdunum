#pragma once

#include <memory>
#include <set>

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace API {

namespace Builder {
class Image;
} // Builder

class Device;
class DeviceMemory;

class LUG_GRAPHICS_API Image {
    friend class Builder::Image;
    friend class Swapchain;

public:
    // TODO: Declare offset and extent outside
    struct Extent {
        uint32_t width;
        uint32_t height;
    };

public:
    Image() = default;

    Image(const Image&) = delete;
    Image(Image&& Image);

    Image& operator=(const Image&) = delete;
    Image& operator=(Image&& Image);

    ~Image();

    explicit operator VkImage() const {
        return _image;
    }

    const Extent& getExtent() const {
        return _extent;
    }

    void destroy();

    VkResult bindMemory(const DeviceMemory& deviceMemory, VkDeviceSize memoryOffset = 0);

    const VkMemoryRequirements& getRequirements() const;
    const DeviceMemory* getDeviceMemory() const;
    VkDeviceSize getDeviceMemoryOffset() const;
    VkFormat getFormat() const;
    uint32_t getMipLevels() const { return _mipLevels; }
    VkImageUsageFlags getUsage() const { return _usage; }
    bool isSwapchainImage() const { return _swapchainImage; }
    VkSampleCountFlagBits getSampleCount() const { return _sampleCount; }

    // Return first format supported by given features and tiling
    static VkFormat findSupportedFormat(const Device& device, const std::set<VkFormat>& formats, VkImageTiling tiling, VkFormatFeatureFlags features);

private:
    explicit Image(VkImage Image, const Device* device, const Extent& extent, VkFormat format, bool swapchainImage);

    static bool isFormatSupported(const Device& device, VkFormat format, VkImageTiling tiling, VkFormatFeatureFlags features);

private:
    VkImage _image{VK_NULL_HANDLE};
    const Device* _device{nullptr};

    const DeviceMemory* _deviceMemory{nullptr};
    VkDeviceSize _deviceMemoryOffset{0};

    Extent _extent{};
    VkFormat _format{VK_FORMAT_UNDEFINED};
    uint32_t _mipLevels{1};
    VkImageUsageFlags _usage{0};
    VkSampleCountFlagBits _sampleCount{VK_SAMPLE_COUNT_1_BIT};
    bool _swapchainImage{false};

    VkMemoryRequirements _requirements{};
};

#include <lug/Graphics/Vulkan/API/Image.inl>

} // API
} // Vulkan
} // Graphics
} // lug
