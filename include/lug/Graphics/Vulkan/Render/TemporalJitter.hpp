#pragma once

#include <cstdint>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

// Pixel offsets in render space, positive right/down, independent of the swapchain slot.
struct TemporalJitter {
    float x{0.f}, y{0.f};
    uint32_t phase{0}, count{0};

    static uint32_t phases(uint32_t renderWidth, uint32_t displayWidth) {
        if (!renderWidth || displayWidth < renderWidth) return 0;
        const float scale = static_cast<float>(displayWidth) / renderWidth;
        const float length = 8.f * (scale * scale);
        return length < 4294967296.f ? static_cast<uint32_t>(length) : 0u;
    }

    static float halton(uint32_t index, uint32_t base) {
        float value = 0.f;
        float fraction = 1.f;
        for (; index; index /= base) {
            fraction /= base;
            value += static_cast<float>(index % base) * fraction;
        }
        return value;
    }

    void advance(bool continuous, uint32_t renderWidth, uint32_t displayWidth) {
        const auto next = phases(renderWidth, displayWidth);
        phase = continuous && next && next == count ? (phase + 1) % next : 0;
        count = next;
        x = count ? halton(phase + 1, 2) - 0.5f : 0.f;
        y = count ? halton(phase + 1, 3) - 0.5f : 0.f;
    }
};

} // Render
} // Vulkan
} // Graphics
} // lug
