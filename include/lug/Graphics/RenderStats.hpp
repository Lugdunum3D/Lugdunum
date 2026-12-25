#pragma once

#include <cstdint>

namespace lug {
namespace Graphics {

/// Snapshot of the last successfully presented frame, across all views.
struct RenderStats {
    struct Frame {
        uint64_t frameNumber{0};
        float frameTimeMs{0.0f}; // Application frame interval supplied to beginFrame.

        uint32_t drawCalls{0};
        uint32_t sceneDrawCalls{0};
        uint32_t skyBoxDrawCalls{0};
        uint32_t postProcessDrawCalls{0};
        uint32_t guiDrawCalls{0};
        uint64_t triangles{0}; // Scene triangles submitted, including instances.

        uint32_t descriptorCacheHits{0};
        uint32_t descriptorCacheMisses{0};
    } frame;

    struct Resources {
        uint32_t descriptorPools{0};
        uint32_t descriptorSets{0}; // Live allocations, including frames in flight.
        uint32_t descriptorSetCapacity{0};
    } resources;
};

} // Graphics
} // lug
