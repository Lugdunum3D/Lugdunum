#include <gtest/gtest.h>
#include <limits>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/Render/GpuProfiler.hpp>

namespace lug {
namespace Graphics {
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

TEST(GpuProfiler, DisabledProfilerDoesNotTouchVulkanOrPublishDurations) {
    Profiler profiler;
    Vulkan::API::CommandBuffer commands;
    RenderStats::Gpu sample;
    profiler.begin(commands, 0, true);
    profiler.beginScene(commands, 0);
    profiler.end(commands, 0);
    profiler.submitted(0, 1);
    sample.frameNumber = 1;
    profiler.collect(0, sample);
    EXPECT_EQ(sample.viewCount, 0u);
    EXPECT_EQ(sample.shadowPasses, 0u);
    EXPECT_EQ(sample.forwardMs, 0.);
    profiler.destroy();
}

} // namespace
} // Graphics
} // lug
