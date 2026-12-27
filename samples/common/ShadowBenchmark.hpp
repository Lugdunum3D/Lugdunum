#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/RenderStats.hpp>

namespace ShadowBenchmark {

using Filter = lug::Graphics::Render::ShadowFilter;

struct Case {
    uint32_t resolution;
    bool sampling;
    Filter filter{Filter::Hard};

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
