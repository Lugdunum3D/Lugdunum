#pragma once

#include <array>
#include <cstdint>

namespace lug {
namespace Graphics {
namespace Render {

constexpr uint8_t MaxShadowCascades = 4;

/// Shadow depth work across views, grouped by cascade index from near to far.
struct ShadowMapStats {
    struct Layer {
        uint32_t selectedCasters{0}; // Before material filtering. A primitive can belong to multiple layers.
        uint32_t drawCalls{0};
    };

    std::array<Layer, MaxShadowCascades> layers{};
    uint32_t emptyLayers{0}; // Cleared without a draw, counted separately for each view.
    uint32_t blendBands{0}; // Nonempty transition bands submitted for lighting, summed across views.
    uint64_t allocatedBytes{0}; // Depth image allocations for all swapchain slots, including alignment.
};

} // Render
} // Graphics
} // lug
