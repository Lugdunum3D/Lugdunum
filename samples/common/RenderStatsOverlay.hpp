#pragma once

#include <array>
#include <cstdint>
#include <lug/Graphics/RenderStats.hpp>
#include <lug/Graphics/Render/View.hpp>

// Record once per frame, even when the sample hides its ImGui window.
class RenderStatsOverlay {
public:
    void record(const lug::Graphics::RenderStats& stats);
    void reset();
    void draw(lug::Graphics::Render::View& view) const;

private:
    struct CacheSample {
        uint32_t hits;
        uint32_t misses;
    };

    static constexpr int historySize = 120;
    lug::Graphics::RenderStats _latest{};
    std::array<float, historySize> _times{};
    std::array<CacheSample, historySize> _cache{};
    int _cursor{0};
    int _count{0};
};
