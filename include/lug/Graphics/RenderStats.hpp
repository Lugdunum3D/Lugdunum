#pragma once

#include <cstdint>

namespace lug {
namespace Graphics {

/// Snapshot of the last successfully presented frame, across all views.
struct RenderStats {
    // Counts before material selection, once per primitive instance per view.
    struct Culling {
        uint32_t candidatePrimitiveSets{0};
        uint32_t culledPrimitiveSets{0};
        uint32_t invalidBounds{0}; // Unknown bounds are kept.
        uint64_t candidateTriangles{0};
        uint64_t culledTriangles{0};
        float queueBuildTimeMs{0.0f}; // CPU time including scene traversal and batching.

        Culling& operator+=(const Culling& other) {
            candidatePrimitiveSets += other.candidatePrimitiveSets;
            culledPrimitiveSets += other.culledPrimitiveSets;
            invalidBounds += other.invalidBounds;
            candidateTriangles += other.candidateTriangles;
            culledTriangles += other.culledTriangles;
            queueBuildTimeMs += other.queueBuildTimeMs;
            return *this;
        }
    };

    struct Frame {
        uint64_t frameNumber{0};
        float frameTimeMs{0.0f}; // Application frame interval supplied to beginFrame.

        uint32_t drawCalls{0};
        uint32_t sceneDrawCalls{0};
        uint32_t shadowDrawCalls{0};
        uint32_t skyBoxDrawCalls{0};
        uint32_t postProcessDrawCalls{0};
        uint32_t guiDrawCalls{0};
        uint64_t triangles{0}; // Scene triangles submitted, including instances.

        Culling culling;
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
