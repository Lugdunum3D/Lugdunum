#pragma once

#include <algorithm>
#include <cstdint>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

// Pixel extents of one view. The camera and presentation keep the display aspect ratio.
struct RenderResolution {
    VkRect2D displayArea{};
    VkExtent2D renderExtent{};
    double scale{1.0}; // Reapply the requested ratio, not the rounded pixel ratio, after a resize.

    static RenderResolution fromDisplay(VkExtent2D display, double scale = 1.0, VkOffset2D origin = {}) {
        if (!display.width || !display.height || !(scale > 0.0 && scale <= 1.0)) {
            return {};
        }
        // Round down per axis, keeping at least one pixel on a non-empty surface.
        const auto pixels = [scale](uint32_t size) {
            return std::max(1u, static_cast<uint32_t>(size * scale));
        };
        return {{origin, display}, {pixels(display.width), pixels(display.height)}, scale};
    }

    bool isScaled() const {
        return renderExtent.width != displayArea.extent.width || renderExtent.height != displayArea.extent.height;
    }

    bool fits(VkExtent2D target) const {
        const auto& area = displayArea;
        return area.extent.width && area.extent.height && area.offset.x >= 0 && area.offset.y >= 0 &&
               area.extent.width <= target.width && area.extent.height <= target.height &&
               static_cast<uint32_t>(area.offset.x) <= target.width - area.extent.width &&
               static_cast<uint32_t>(area.offset.y) <= target.height - area.extent.height;
    }

    VkRect2D displayScissor(VkRect2D rect) const {
        // The final draw keeps the exact clip, independent of render scale.
        auto clipped = RenderResolution{displayArea, displayArea.extent}.localScissor(rect);
        clipped.offset.x += displayArea.offset.x;
        clipped.offset.y += displayArea.offset.y;
        return clipped;
    }

    // Offscreen attachments start at (0, 0). Clip in display space, then round
    // the two edges outwards so a partially covered pixel survives downscaling.
    VkRect2D localScissor(VkRect2D rect) const {
        VkRect2D result{};
        const auto axis = [](int32_t view, int32_t start, uint32_t length, uint32_t display, uint32_t render,
                             int32_t& offset, uint32_t& extent) {
            const int64_t relative = static_cast<int64_t>(start) - view;
            const int64_t left = std::max<int64_t>(0, relative);
            const int64_t right = std::min<int64_t>(display, relative + length);
            if (left < right) {
                offset = static_cast<int32_t>(left * render / display);
                extent = static_cast<uint32_t>((right * render + display - 1) / display - offset);
            }
        };
        axis(displayArea.offset.x, rect.offset.x, rect.extent.width, displayArea.extent.width, renderExtent.width,
             result.offset.x, result.extent.width);
        axis(displayArea.offset.y, rect.offset.y, rect.extent.height, displayArea.extent.height, renderExtent.height,
             result.offset.y, result.extent.height);
        return result;
    }
};

} // Render
} // Vulkan
} // Graphics
} // lug
