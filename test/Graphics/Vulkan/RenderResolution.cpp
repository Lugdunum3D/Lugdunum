#include <lug/Graphics/Vulkan/Render/RenderResolution.hpp>
#include <iostream>
#include <limits>

using lug::Graphics::Vulkan::Render::RenderResolution;

#define CHECK(condition) do { if (!(condition)) { std::cerr << "Failed: " #condition << '\n'; return 1; } } while (false)

int main() {
    const auto native = RenderResolution::fromDisplay({853, 481});
    CHECK(!native.isScaled() && native.renderExtent.width == 853 && native.renderExtent.height == 481);
    const auto hd = RenderResolution::fromDisplay({1920, 1080}, 2.0 / 3.0);
    CHECK(hd.isScaled() && hd.renderExtent.width == 1280 && hd.renderExtent.height == 720);
    const auto reduced = RenderResolution::fromDisplay({1280, 720}, 2.0 / 3.0);
    CHECK(reduced.displayExtent.width == 1280 && reduced.displayExtent.height == 720);
    CHECK(reduced.renderExtent.width == 853 && reduced.renderExtent.height == 480);
    const auto tiny = RenderResolution::fromDisplay({1, 5}, 0.5);
    CHECK(tiny.renderExtent.width == 1 && tiny.renderExtent.height == 2);
    CHECK(RenderResolution::fromDisplay({0, 720}).renderExtent.height == 0);
    CHECK(RenderResolution::fromDisplay({1280, 0}).renderExtent.width == 0);
    for (double scale : {0.0, -1.0, 1.1, std::numeric_limits<double>::quiet_NaN()}) {
        CHECK(RenderResolution::fromDisplay({1280, 720}, scale).renderExtent.width == 0);
    }

    const VkOffset2D origin{100, 50};
    const auto full = reduced.localScissor(origin, {{0, 0}, {1920, 1080}});
    CHECK(full.offset.x == 0 && full.offset.y == 0 && full.extent.width == 853 && full.extent.height == 480);
    const auto partial = reduced.localScissor(origin, {{740, 410}, {650, 400}});
    CHECK(partial.offset.x == 426 && partial.offset.y == 240 && partial.extent.width == 427 && partial.extent.height == 240);
    const auto last = reduced.localScissor(origin, {{1379, 769}, {1, 1}});
    CHECK(last.offset.x == 852 && last.offset.y == 479 && last.extent.width == 1 && last.extent.height == 1);
    CHECK(reduced.localScissor(origin, {{0, 0}, {100, 100}}).extent.width == 0);
    CHECK(reduced.localScissor(origin, {{107, 57}, {0, 1}}).extent.width == 0);
    std::cout << "PASS native, scaled, tiny, invalid sizes and clipped view-local scissors\n";
}
