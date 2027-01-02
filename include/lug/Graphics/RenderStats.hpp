#pragma once

#include <cstdint>
#include <lug/Graphics/Render/ShadowMapStats.hpp>

namespace lug {
namespace Graphics {

/// Snapshot of the last successfully presented frame, across all views.
struct RenderStats {
    // Counts before material selection, once per primitive instance per view.
    struct Culling {
        uint32_t candidatePrimitiveSets{0};
        uint32_t culledPrimitiveSets{0};
        uint32_t invalidBounds{0}; // Unknown bounds are kept.
        uint64_t candidateLights{0}; // Includes global lights, counted once per view.
        uint64_t culledLights{0};
        uint64_t candidateTriangles{0};
        uint64_t culledTriangles{0};
        float queueBuildTimeMs{0.0f}; // CPU time including scene traversal and batching.

        Culling& operator+=(const Culling& other) {
            candidatePrimitiveSets += other.candidatePrimitiveSets;
            culledPrimitiveSets += other.culledPrimitiveSets;
            invalidBounds += other.invalidBounds;
            candidateLights += other.candidateLights;
            culledLights += other.culledLights;
            candidateTriangles += other.candidateTriangles;
            culledTriangles += other.culledTriangles;
            queueBuildTimeMs += other.queueBuildTimeMs;
            return *this;
        }
    };

    /// Completed GPU work for an earlier frame. A zero frame number means no sample.
    /// Durations sum the sequential views. Individual intervals can overlap.
    struct Gpu {
        uint64_t frameNumber{0};
        uint32_t viewCount{0};
        uint32_t shadowPasses{0}; // One timed interval per view with shadows, including all its layers.
        double shadowMs{0.0};
        double sceneMs{0.0};   // Main pass including the optional resolve or temporal upscale.
        double forwardMs{0.0}; // Historical span through the scene and its resolves.
        uint32_t resolvePasses{0};
        uint32_t upscalePasses{0};
        double upscaleMs{0.0};
        uint32_t bloomPasses{0};
        double geometryMs{0.0}; // Main render pass including the skybox.
        double resolveMs{0.0};  // Time from geometry completion to the last resolve.
        double bloomMs{0.0};    // Glow copy, blur and blend, including gaps between submissions.
        double toneMappingMs{0.0};
        double viewMs{0.0};     // First GPU marker through tone mapping, before GUI and presentation.
    };

    struct Frame {
        uint64_t frameNumber{0};
        float frameTimeMs{0.0f}; // Application frame interval supplied to beginFrame.

        uint32_t drawCalls{0};
        uint32_t sceneDrawCalls{0};
        uint32_t shadowDrawCalls{0};
        uint32_t forwardPlusViews{0}; // Views that actually used the per-fragment light masks.
        float lightGridMs{0.f}; // CPU construction and upload, summed across views.
        uint32_t shadowLayers{0}; // Depth layers recorded across all views, including clear-only layers.
        uint32_t shadowFilterMask{0}; // One bit per ShadowFilter submitted for lighting across all views.
        uint32_t skyBoxDrawCalls{0};
        uint32_t postProcessDrawCalls{0};
        uint32_t guiDrawCalls{0};
        uint64_t triangles{0}; // Scene triangles submitted, including instances.

        Render::ShadowMapStats shadowMaps;
        Gpu gpu;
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
