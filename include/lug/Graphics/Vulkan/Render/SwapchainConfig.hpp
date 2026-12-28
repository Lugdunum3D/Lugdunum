#pragma once

#include <algorithm>
#include <lug/Graphics/FrameStatus.hpp>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

// Surface-dependent settings shared by initial creation and recreation.
struct SwapchainConfig {
    VkExtent2D extent{};
    uint32_t minImageCount{0};
    VkImageUsageFlags usage{0};
    VkSurfaceTransformFlagBitsKHR transform{};

    FrameStatus select(const VkSurfaceCapabilitiesKHR& caps, VkExtent2D window, bool readback) {
        *this = {};
        const auto min = caps.minImageExtent;
        const auto max = caps.maxImageExtent;
        const auto current = caps.currentExtent;
        if (!window.width || !window.height || !current.width || !current.height || !max.width || !max.height) {
            return FrameStatus::Deferred;
        }

        if (min.width > max.width || min.height > max.height || !caps.minImageCount ||
            (caps.maxImageCount && caps.maxImageCount < caps.minImageCount)) {
            return FrameStatus::Error;
        }
        VkExtent2D size = current;
        if (current.width == UINT32_MAX && current.height == UINT32_MAX) {
            size.width = std::max(min.width, std::min(max.width, window.width));
            size.height = std::max(min.height, std::min(max.height, window.height));
        }
        // Fixed extents must be used verbatim. Render targets use 16-bit pixel sizes.
        if (size.width < min.width || size.height < min.height || size.width > max.width ||
            size.height > max.height || size.width > UINT16_MAX || size.height > UINT16_MAX) {
            return FrameStatus::Error;
        }

        // The window clears via transfer, then renders directly into the image.
        constexpr VkImageUsageFlags required = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if ((caps.supportedUsageFlags & required) != required) {
            return FrameStatus::Error;
        }
        extent = size;
        minImageCount = std::max(3u, caps.minImageCount);
        if (caps.maxImageCount) {
            minImageCount = std::min(minImageCount, caps.maxImageCount);
        }
        usage = required;
        if (readback && (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {
            usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        }
        transform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
        return FrameStatus::Ready;
    }
};

} // Render
} // Vulkan
} // Graphics
} // lug
