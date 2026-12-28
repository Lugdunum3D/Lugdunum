#pragma once

#include <cstddef>
#include <lug/Graphics/Vulkan/API/Swapchain.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

// Compare the images actually returned by the driver. minImageCount is only a lower bound.
struct SwapchainChanges {
    struct Properties {
        VkExtent2D extent;
        std::size_t imageCount;
        VkSurfaceFormatKHR format;
    };

    bool extentChanged;
    bool imageCountChanged;
    bool formatChanged;

    static SwapchainChanges between(const Properties& before, const Properties& after) {
        return {
            before.extent.width != after.extent.width || before.extent.height != after.extent.height,
            before.imageCount != after.imageCount,
            before.format.format != after.format.format || before.format.colorSpace != after.format.colorSpace
        };
    }

    static SwapchainChanges between(const API::Swapchain& before, const API::Swapchain& after) {
        return between(Properties{before.getExtent(), before.getImages().size(), before.getFormat()},
                       Properties{after.getExtent(), after.getImages().size(), after.getFormat()});
    }

    // Per-image resources can be resized. Render passes still depend on the surface format.
    bool requiresRendererReinitialization() const {
        return formatChanged;
    }
};

} // Render
} // Vulkan
} // Graphics
} // lug
