#include <lug/Graphics/Vulkan/Render/RenderResolution.hpp>
#include <lug/Graphics/Vulkan/Render/TemporalJitter.hpp>
#include "../BilinearReference.hpp"
#include "../PbrColorReference.hpp"
#include <iostream>
#include <limits>

using lug::Graphics::Vulkan::Render::RenderResolution;

#define CHECK(condition) do { if (!(condition)) { std::cerr << "Failed: " #condition << '\n'; return 1; } } while (false)

int main() {
    lug::Graphics::Vulkan::Render::TemporalJitter jitter;
    CHECK(!jitter.phases(0, 1280) && !jitter.phases(1920, 1280));
    jitter.advance(false, 1280, 1280);
    CHECK(jitter.phase == 0 && jitter.count == 8 && jitter.x == 0.f && std::abs(jitter.y + 1.f / 6.f) < 1.e-6f);
    jitter.advance(true, 853, 1280);
    CHECK(jitter.phase == 0 && jitter.count == 18);
    for (unsigned phase = 1; phase <= 36; ++phase) {
        jitter.advance(true, 853, 1280);
        CHECK(jitter.phase == phase % 18 && std::abs(jitter.x) < .5f && std::abs(jitter.y) < .5f);
    }
    jitter.advance(true, 853, 1280);
    CHECK(jitter.x == -.25f);
    jitter.advance(false, 853, 1280);
    CHECK(!jitter.phase && jitter.x == 0.f);

    const auto native = RenderResolution::fromDisplay({853, 481});
    CHECK(!native.isScaled() && native.renderExtent.width == 853 && native.renderExtent.height == 481);
    const auto hd = RenderResolution::fromDisplay({1920, 1080}, 2.0 / 3.0);
    CHECK(hd.isScaled() && hd.renderExtent.width == 1280 && hd.renderExtent.height == 720);
    const auto reduced = RenderResolution::fromDisplay({1280, 720}, 2.0 / 3.0, {100, 50});
    CHECK(reduced.displayArea.extent.width == 1280 && reduced.displayArea.extent.height == 720);
    CHECK(reduced.fits({1380, 770}) && !reduced.fits({1379, 770}) && !reduced.fits({1380, 769}));
    CHECK(!RenderResolution::fromDisplay({100, 100}, 0.5, {-1, 0}).fits({1280, 720}));
    CHECK(!RenderResolution::fromDisplay({0, 100}).fits({1280, 720}));
    CHECK(reduced.renderExtent.width == 853 && reduced.renderExtent.height == 480);
    const auto tiny = RenderResolution::fromDisplay({1, 5}, 0.5);
    CHECK(tiny.renderExtent.width == 1 && tiny.renderExtent.height == 2);
    CHECK(RenderResolution::fromDisplay({0, 720}).renderExtent.height == 0);
    CHECK(RenderResolution::fromDisplay({1280, 0}).renderExtent.width == 0);
    for (double scale : {0.0, -1.0, 1.1, std::numeric_limits<double>::quiet_NaN()}) {
        CHECK(RenderResolution::fromDisplay({1280, 720}, scale).renderExtent.width == 0);
    }

    const auto full = reduced.localScissor({{0, 0}, {1920, 1080}});
    CHECK(full.offset.x == 0 && full.offset.y == 0 && full.extent.width == 853 && full.extent.height == 480);
    const auto partial = reduced.localScissor({{740, 410}, {650, 400}});
    const auto finalClip = reduced.displayScissor({{741, 411}, {650, 400}});
    CHECK(finalClip.offset.x == 741 && finalClip.offset.y == 411);
    CHECK(finalClip.extent.width == 639 && finalClip.extent.height == 359);
    CHECK(reduced.displayScissor({{0, 0}, {10, 10}}).extent.width == 0);
    CHECK(partial.offset.x == 426 && partial.offset.y == 240 && partial.extent.width == 427 && partial.extent.height == 240);
    const auto last = reduced.localScissor({{1379, 769}, {1, 1}});
    CHECK(last.offset.x == 852 && last.offset.y == 479 && last.extent.width == 1 && last.extent.height == 1);
    CHECK(reduced.localScissor({{0, 0}, {100, 100}}).extent.width == 0);
    CHECK(reduced.localScissor({{107, 57}, {0, 1}}).extent.width == 0);
    std::cout << "PASS native, scaled, tiny, invalid sizes and clipped view-local scissors\n";

    for (uint32_t i = 0; i < 853; ++i) {
        const auto nativeTap = pbr::linearTaps(i, 853, 853);
        CHECK(nativeTap.first == i && nativeTap.weight == 0.);
        const auto single = pbr::linearTaps(i, 1, 853);
        CHECK(single.first == 0 && single.second == 0);
    }
    const auto left = pbr::linearTaps(0, 2, 4);
    const auto right = pbr::linearTaps(3, 2, 4);
    CHECK(left.first == 0 && left.second == 0 && right.first == 1 && right.second == 1);
    const auto x = pbr::linearTaps(1, 2, 4);
    const auto y = pbr::linearTaps(1, 2, 3);
    CHECK(x.first == 0 && x.second == 1 && x.weight == 0.25);
    CHECK(y.first == 0 && y.second == 1 && y.weight == 0.5);
    CHECK(pbr::bilinear(0., 4., 2., 10., x.weight, y.weight) == 2.5);
    const auto center = pbr::linearTaps(426, 568, 853);
    CHECK(center.first == 283 && center.second == 284 && center.weight == 0.5);
    const auto halfway = pbr::linearTaps(587, 853, 1280);
    CHECK(halfway.first == 391 && halfway.weight * 256. == 3.5);
    // A bright texel next to black distinguishes linear HDR filtering from interpolation in SDR.
    const double hdr = pbr::bilinear(0., 4., 0., 4., x.weight, y.weight);
    CHECK(hdr == 1. && pbr::evaluateOutput(hdr, 0.).sdr == 224);
    CHECK(std::round(x.weight * pbr::evaluateOutput(4., 0.).sdr) == 64);
    std::cout << "PASS pixel centers, clamp-to-edge, bilinear weights and HDR before tone mapping\n";
}
