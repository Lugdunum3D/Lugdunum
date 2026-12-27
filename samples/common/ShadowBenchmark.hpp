#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/Render/ShadowCascade.hpp>
#include <lug/Graphics/RenderStats.hpp>

namespace ShadowBenchmark {

using Filter = lug::Graphics::Render::ShadowFilter;

struct Case {
    uint32_t resolution;
    bool sampling;
    Filter filter{Filter::Hard};
    uint8_t cascadeCount{1};

    lug::Graphics::Render::DirectionalShadowSettings settings(float distance) const {
        lug::Graphics::Render::DirectionalShadowSettings result;
        result.enabled = resolution != 0;
        result.resolution = resolution;
        result.cascadeCount = cascadeCount;
        result.samplingEnabled = sampling;
        result.filter = filter;
        result.maxDistance = distance;
        return result;
    }

    uint32_t filterMask() const {
        return sampling ? 1u << static_cast<uint32_t>(filter) : 0u;
    }

    const char* name() const {
        return !resolution ? "Disabled" : sampling ? "FullShadows" : "DepthOnly";
    }
};

// One reference per view. Alternate the order within each pair at the same resolution.
constexpr Case cases[] = {
    {0, false}, {512, false}, {512, true}, {1024, true}, {1024, false},
    {2048, false}, {2048, true}, {4096, true}, {4096, false}
};

// Keep the resolution profile above intact. Rotate the filter order across resolutions.
constexpr Case filteringCases[] = {
    {0, false},
    {1024, false}, {1024, true, Filter::Hard}, {1024, true, Filter::PCF2x2}, {1024, true, Filter::PCF3x3},
    {2048, false}, {2048, true, Filter::PCF2x2}, {2048, true, Filter::PCF3x3}, {2048, true, Filter::Hard},
    {4096, false}, {4096, true, Filter::PCF3x3}, {4096, true, Filter::Hard}, {4096, true, Filter::PCF2x2}
};

// Isolate depth generation even for the single-map reference. Alternate the order by size.
constexpr Case depthOnly(uint32_t resolution, uint8_t layers) {
    return {resolution, false, Filter::Hard, layers};
}

constexpr Case cascadeCases[] = {
    {0, false},
    depthOnly(1024, 1), depthOnly(1024, 2), depthOnly(1024, 3), depthOnly(1024, 4),
    depthOnly(1536, 4), depthOnly(1536, 3), depthOnly(1536, 2), depthOnly(1536, 1),
    depthOnly(2048, 1), depthOnly(2048, 2), depthOnly(2048, 3), depthOnly(2048, 4)
};

// A clear-only layer is valid. An allocation failure also gives zero draws, but records no layers.
inline bool matchesCascades(const Case& test, const lug::Graphics::Render::DirectionalShadowCascades& cascades,
                            const lug::Graphics::RenderStats::Frame& frame) {
    const uint32_t count = test.resolution ? test.cascadeCount : 0;
    const auto& maps = frame.shadowMaps;
    if (frame.guiDrawCalls || frame.shadowFilterMask || test.sampling ||
        cascades.error != lug::Graphics::Render::DirectionalShadowCascades::Error::None ||
        count > maps.layers.size() || cascades.layout.count != count || frame.shadowLayers != count ||
        (maps.allocatedBytes != 0) != (test.resolution != 0)) {
        return false;
    }

    uint32_t draws = 0, empty = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& layer = maps.layers[i];
        if (cascades.layers[i].mapResolution != test.resolution ||
            cascades.layers[i].casters.primitiveIndices.size() != layer.selectedCasters ||
            layer.drawCalls > layer.selectedCasters) {
            return false;
        }
        draws += layer.drawCalls;
        empty += layer.drawCalls == 0;
    }
    return draws == frame.shadowDrawCalls && empty == maps.emptyLayers;
}

inline const char* filterName(uint32_t mask) {
    switch (mask) {
        case 0: return "None";
        case 1u << static_cast<uint32_t>(Filter::Hard): return "Hard";
        case 1u << static_cast<uint32_t>(Filter::PCF2x2): return "PCF2x2";
        case 1u << static_cast<uint32_t>(Filter::PCF3x3): return "PCF3x3";
        default: return "Mixed";
    }
}

// Timestamp results follow swapchain image reuse, not presentation order.
struct Samples {
    uint64_t firstFrame{0};
    std::vector<uint8_t> received;
    std::vector<double> queue, forward, scene, shadow;

    bool measure(const lug::Graphics::RenderStats::Frame& frame) {
        if (received.empty()) {
            firstFrame = frame.frameNumber;
        }
        if (frame.frameNumber != firstFrame + received.size()) {
            return false;
        }
        received.push_back(0);
        queue.push_back(frame.culling.queueBuildTimeMs);
        return true;
    }

    bool collect(const lug::Graphics::RenderStats::Gpu& gpu, bool shadows) {
        if (!gpu.frameNumber || gpu.frameNumber < firstFrame) {
            return true;
        }
        const auto index = gpu.frameNumber - firstFrame;
        if (index >= received.size()) {
            return true; // An extra frame rendered while draining the last queries.
        }
        if (received[index] || gpu.viewCount != 1 || gpu.shadowPasses != (shadows ? 1u : 0u) ||
            !std::isfinite(gpu.forwardMs) || !std::isfinite(gpu.sceneMs) || !std::isfinite(gpu.shadowMs) ||
            gpu.forwardMs <= 0.0 || gpu.sceneMs < 0.0 || gpu.shadowMs < 0.0 || (!shadows && gpu.shadowMs != 0.0)) {
            return false;
        }
        received[index] = 1;
        forward.push_back(gpu.forwardMs);
        scene.push_back(gpu.sceneMs);
        shadow.push_back(gpu.shadowMs);
        return true;
    }

    std::size_t missing() const { return received.size() - forward.size(); }
};

struct Distribution {
    double mean, median, p95, p99;
};

// Requires a nonempty series. Use the same nearest ranks as the frame-time CSV.
inline Distribution summarize(std::vector<double>& values) {
    std::sort(values.begin(), values.end());
    const auto n = values.size();
    double total = 0.0;
    for (double value : values) {
        total += value;
    }
    return {total / n, (values[(n - 1) / 2] + values[n / 2]) * 0.5,
            values[(95 * n - 1) / 100], values[(99 * n - 1) / 100]};
}

} // ShadowBenchmark
