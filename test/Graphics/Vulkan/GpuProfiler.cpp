#include <gtest/gtest.h>
#include <limits>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Device.hpp>
#include <lug/Graphics/Vulkan/Render/GpuProfiler.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

// Seed pending CPU records without a Vulkan device or a driver.
struct GpuProfilerTest {
    static auto& slots(GpuProfiler& profiler) { return profiler._slots; }
};

} // Render
} // Vulkan

namespace {

using Profiler = Vulkan::Render::GpuProfiler;
using Clock = Profiler::Clock;

TEST(GpuProfiler, RequiresUsableQueueTimestamps) {
    EXPECT_TRUE((Clock{36, 1.f}.supported()));
    EXPECT_TRUE((Clock{64, 0.5f}.supported()));
    for (auto bits : {0u, 35u, 65u}) {
        const Clock clock{bits, 1.f};
        EXPECT_FALSE(clock.supported());
        EXPECT_EQ(clock.milliseconds(1, 2), 0.);
    }
    for (auto period : {0.f, -1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        EXPECT_FALSE((Clock{64, period}.supported()));
    }
}

TEST(GpuProfiler, ConvertsNanosecondsAndKeepsPrecisionForLargeCounters) {
    const Clock clock{64, 2.5f};
    EXPECT_DOUBLE_EQ(clock.milliseconds(24, 400024), 1.);
    EXPECT_DOUBLE_EQ(clock.milliseconds(UINT64_MAX - 1, UINT64_MAX), 0.0000025);
    EXPECT_EQ(clock.milliseconds(42, 42), 0.);
}

TEST(GpuProfiler, HandlesCounterWrapOnBothNarrowAndFullWidthQueues) {
    const Clock narrow{36, 1.f};
    const Clock full{64, 1.f};
    EXPECT_DOUBLE_EQ(narrow.milliseconds((uint64_t{1} << 36) - 3, 5), 0.000008);
    EXPECT_DOUBLE_EQ(narrow.milliseconds(0, 1000000), 1.);
    EXPECT_DOUBLE_EQ(full.milliseconds(UINT64_MAX - 2, 5), 0.000008);
}

TEST(GpuProfiler, PacksOnlyWrittenQueriesAndKeepsTheHistoricalSpans) {
    const Clock clock{64, 1000000.f};
    for (bool shadows : {false, true}) {
        for (bool resolve : {false, true}) {
            for (bool bloom : {false, true}) {
                const Profiler::Layout layout{shadows, resolve, bloom};
                // Scene starts before shadow completion. Submission gaps also count in the view.
                const uint64_t ticks[]{10, 14, 13, 21, 23, 28, 30};
                std::vector<uint64_t> packed;
                if (shadows) {
                    packed.insert(packed.end(), ticks, ticks + 2);
                }
                packed.insert(packed.end(), ticks + 2, ticks + (resolve ? 5 : 4));
                packed.insert(packed.end(), ticks + 5, ticks + 7);
                ASSERT_EQ(layout.count(), packed.size());
                RenderStats::Gpu gpu;
                layout.accumulate(clock, packed.data(), gpu);
                EXPECT_EQ(gpu.viewCount, 1u);
                EXPECT_EQ(gpu.shadowPasses, shadows ? 1u : 0u);
                EXPECT_EQ(gpu.resolvePasses, resolve ? 1u : 0u);
                EXPECT_EQ(gpu.bloomPasses, bloom ? 1u : 0u);
                EXPECT_EQ(gpu.shadowMs, shadows ? 4. : 0.);
                EXPECT_EQ(gpu.geometryMs, 8.);
                EXPECT_EQ(gpu.resolveMs, resolve ? 2. : 0.);
                EXPECT_EQ(gpu.sceneMs, resolve ? 10. : 8.);
                EXPECT_EQ(gpu.forwardMs, gpu.sceneMs + (shadows ? 3. : 0.));
                EXPECT_EQ(gpu.bloomMs, bloom ? (resolve ? 5. : 7.) : 0.);
                EXPECT_EQ(gpu.toneMappingMs, 2.);
                EXPECT_EQ(gpu.viewMs, shadows ? 20. : 17.);
            }
        }
    }
}

TEST(GpuProfiler, AccumulatesSequentialViewsAcrossCounterWrap) {
    const Clock clock{36, 1000000.f};
    RenderStats::Gpu gpu;
    const uint64_t first[]{(uint64_t{1} << 36) - 4, 2, 4, 5};
    const uint64_t second[]{6, 8, 11, 14, 16};
    Profiler::Layout{}.accumulate(clock, first, gpu);
    Profiler::Layout{false, true, true}.accumulate(clock, second, gpu);
    EXPECT_EQ(gpu.viewCount, 2u);
    EXPECT_EQ(gpu.forwardMs, 11.);
    EXPECT_EQ(gpu.viewMs, 19.);
    EXPECT_EQ(gpu.resolvePasses, 1u);
    EXPECT_EQ(gpu.resolveMs, 3.);
    EXPECT_EQ(gpu.bloomMs, 3.);
    EXPECT_EQ(gpu.toneMappingMs, 3.);
}

TEST(GpuProfiler, DiscardsEveryPendingLayoutWithoutResizing) {
    Profiler profiler;
    auto& slots = Vulkan::Render::GpuProfilerTest::slots(profiler);
    slots.resize(3);
    for (uint32_t image = 0; image < slots.size(); ++image) {
        slots[image].layout = {true, true, true};
        profiler.submitted(image, 120 + image);
        ASSERT_EQ(slots[image].frameNumber, 120 + image);
    }
    profiler.discardPendingSamples();
    ASSERT_EQ(slots.size(), 3u);
    for (const auto& slot : slots) {
        EXPECT_EQ(slot.frameNumber, 0u);
        EXPECT_FALSE(slot.layout.shadows || slot.layout.resolve || slot.layout.bloom);
    }
}

TEST(GpuProfiler, RejectsStaleFrameWithoutConsumingOtherImages) {
    Profiler profiler;
    auto& slots = Vulkan::Render::GpuProfilerTest::slots(profiler);
    slots.resize(2);
    profiler.submitted(0, 112);
    profiler.submitted(1, 113);
    RenderStats::Gpu sample;
    sample.frameNumber = 114;
    profiler.collect(0, sample);
    EXPECT_EQ(slots[0].frameNumber, 0u);
    EXPECT_EQ(slots[1].frameNumber, 113u);
    EXPECT_EQ(sample.viewCount, 0u);
    EXPECT_EQ(sample.frameNumber, 114u);
}

TEST(GpuProfiler, RejectsEmptyOrOverflowingPoolBeforeTouchingVulkan) {
    Vulkan::API::Device device;
    Profiler profiler;
    constexpr auto count = Profiler::Layout{true, true, true}.count();
    for (auto images : {0u, UINT32_MAX / count + 1u, UINT32_MAX}) {
        profiler.init(device, 0, images);
        EXPECT_TRUE(Vulkan::Render::GpuProfilerTest::slots(profiler).empty());
    }
}

void checkIgnoredImage(Profiler& profiler, uint32_t image) {
    Vulkan::API::CommandBuffer commands;
    RenderStats::Gpu sample;
    profiler.begin(commands, image, {true, true, true});
    profiler.beginScene(commands, image);
    profiler.endGeometry(commands, image);
    profiler.endResolve(commands, image);
    profiler.beginToneMapping(commands, image);
    profiler.endToneMapping(commands, image);
    profiler.submitted(image, 1);
    sample.frameNumber = 1;
    profiler.collect(image, sample);
    EXPECT_EQ(sample.viewCount, 0u);
    EXPECT_EQ(sample.shadowPasses, 0u);
    EXPECT_EQ(sample.forwardMs, 0.);
    EXPECT_EQ(sample.viewMs, 0.);
}

TEST(GpuProfiler, DisabledProfilerDoesNotTouchVulkanOrPublishDurations) {
    Profiler profiler;
    checkIgnoredImage(profiler, 0);
    profiler.destroy();
}

TEST(GpuProfiler, IgnoresRetiredImageIndicesAfterShrinking) {
    Profiler profiler;
    auto& slots = Vulkan::Render::GpuProfilerTest::slots(profiler);
    slots.resize(2);
    profiler.submitted(1, 10);
    for (auto index : {2u, 3u, UINT32_MAX}) {
        checkIgnoredImage(profiler, index);
    }
    EXPECT_EQ(slots[1].frameNumber, 10u);
}

} // namespace
} // Graphics
} // lug
