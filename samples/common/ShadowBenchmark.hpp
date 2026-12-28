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
    bool blendEnabled{true};

    lug::Graphics::Render::DirectionalShadowSettings settings(float distance) const {
        lug::Graphics::Render::DirectionalShadowSettings result;
        result.enabled = resolution != 0;
        result.resolution = resolution;
        result.cascadeCount = cascadeCount;
        result.samplingEnabled = sampling;
        result.blendEnabled = blendEnabled;
        result.filter = filter;
        result.maxDistance = distance;
        return result;
    }

    uint32_t filterMask() const {
        return sampling ? 1u << static_cast<uint32_t>(filter) : 0u;
    }

    const char* name() const {
        if (!resolution || !sampling) {
            return resolution ? "DepthOnly" : "Disabled";
        }
        if (!blendEnabled) {
            return "HardSplit";
        }
        return cascadeCount > 1 ? "Blended" : "FullShadows";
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
constexpr Case depthOnly(uint32_t resolution, uint8_t layers, Filter filter = Filter::Hard) {
    return {resolution, false, filter, layers};
}

constexpr Case cascadeCases[] = {
    {0, false},
    depthOnly(1024, 1), depthOnly(1024, 2), depthOnly(1024, 3), depthOnly(1024, 4),
    depthOnly(1536, 4), depthOnly(1536, 3), depthOnly(1536, 2), depthOnly(1536, 1),
    depthOnly(2048, 1), depthOnly(2048, 2), depthOnly(2048, 3), depthOnly(2048, 4)
};

// Same PCF sampler and fitted overlap for each group. Only the lighting UBO changes.
// Alternate the sampling order. A single map has no blended counterpart.
constexpr Case hardSplit(uint32_t size, uint8_t count) {
    return {size, true, Filter::PCF3x3, count, false};
}

constexpr Case blended(uint32_t size, uint8_t count) {
    return {size, true, Filter::PCF3x3, count, true};
}

constexpr Case samplingCases[] = {
    {0, false},
    depthOnly(2048, 1, Filter::PCF3x3), hardSplit(2048, 1),
    depthOnly(1024, 3, Filter::PCF3x3), hardSplit(1024, 3), blended(1024, 3),
    blended(1024, 4), hardSplit(1024, 4), depthOnly(1024, 4, Filter::PCF3x3),
    depthOnly(1536, 3, Filter::PCF3x3), hardSplit(1536, 3), blended(1536, 3),
    blended(2048, 3), hardSplit(2048, 3), depthOnly(2048, 3, Filter::PCF3x3)
};

// A clear-only layer is valid. An allocation failure also gives zero draws, but records no layers.
inline bool matchesCascades(const Case& test, const lug::Graphics::Render::DirectionalShadowCascades& cascades,
                            const lug::Graphics::RenderStats::Frame& frame) {
    const uint32_t count = test.resolution ? test.cascadeCount : 0;
    const auto& maps = frame.shadowMaps;
    const uint32_t bands = count && test.sampling && test.blendEnabled ? count - 1 : 0;
    if (frame.guiDrawCalls || frame.shadowFilterMask != test.filterMask() || maps.blendBands != bands ||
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
    std::vector<double> queue, forward, scene, shadow, geometry, resolve, bloom, toneMapping, view;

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

    bool collect(const lug::Graphics::RenderStats::Gpu& gpu, bool shadows, bool msaa = false, bool withBloom = false) {
        if (!gpu.frameNumber || gpu.frameNumber < firstFrame) {
            return true;
        }
        const auto index = gpu.frameNumber - firstFrame;
        if (index >= received.size()) {
            return true; // An extra frame rendered while draining the last queries.
        }
        if (received[index] || gpu.viewCount != 1 || gpu.shadowPasses != (shadows ? 1u : 0u) ||
            gpu.resolvePasses != (msaa ? 1u : 0u) || gpu.bloomPasses != (withBloom ? 1u : 0u) ||
            gpu.forwardMs <= 0.0 || gpu.viewMs < gpu.forwardMs || gpu.sceneMs > gpu.forwardMs ||
            (!shadows && gpu.shadowMs != 0.0) || (!msaa && gpu.resolveMs != 0.0) || (!withBloom && gpu.bloomMs != 0.0) ||
            std::abs(gpu.sceneMs - gpu.geometryMs - gpu.resolveMs) > 1.e-6) {
            return false;
        }
        for (double ms : {gpu.shadowMs, gpu.forwardMs, gpu.sceneMs, gpu.geometryMs, gpu.resolveMs,
                          gpu.bloomMs, gpu.toneMappingMs, gpu.viewMs}) {
            if (!std::isfinite(ms) || ms < 0.0 || ms > gpu.viewMs) {
                return false;
            }
        }
        received[index] = 1;
        forward.push_back(gpu.forwardMs);
        scene.push_back(gpu.sceneMs);
        shadow.push_back(gpu.shadowMs);
        geometry.push_back(gpu.geometryMs);
        resolve.push_back(gpu.resolveMs);
        bloom.push_back(gpu.bloomMs);
        toneMapping.push_back(gpu.toneMappingMs);
        view.push_back(gpu.viewMs);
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
