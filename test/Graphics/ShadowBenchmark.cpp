#include <gtest/gtest.h>
#include "ShadowBenchmark.hpp"

namespace {
using lug::Graphics::RenderStats;
using ShadowBenchmark::Samples;

TEST(ShadowBenchmark, IncludesOneReferenceAndFourMatchedPairs) {
    unsigned disabled = 0;
    for (auto test : ShadowBenchmark::cases) {
        if (!test.resolution) {
            EXPECT_FALSE(test.sampling);
            ++disabled;
        }
    }
    EXPECT_EQ(disabled, 1u);
    for (auto size : {512u, 1024u, 2048u, 4096u}) {
        for (bool sample : {false, true}) {
            unsigned count = 0;
            for (auto test : ShadowBenchmark::cases) {
                count += test.resolution == size && test.sampling == sample;
            }
            EXPECT_EQ(count, 1u);
        }
    }
}

TEST(ShadowBenchmark, FilteringPairsEachResolutionWithOneDepthPassAndThreeFilters) {
    unsigned disabled = 0;
    for (auto test : ShadowBenchmark::filteringCases) {
        if (!test.resolution) {
            EXPECT_FALSE(test.sampling);
            ++disabled;
        }
    }
    EXPECT_EQ(disabled, 1u);
    for (auto resolution : {1024u, 2048u, 4096u}) {
        unsigned count = 0, depth = 0, filters = 0;
        for (auto test : ShadowBenchmark::filteringCases) {
            if (test.resolution == resolution) {
                ++count;
                depth += !test.sampling;
                filters |= test.filterMask();
            }
        }
        EXPECT_EQ(count, 4u);
        EXPECT_EQ(depth, 1u);
        EXPECT_EQ(filters, 7u);
    }
}

TEST(ShadowBenchmark, ReportsTheSubmittedFilterAndDistinguishesUnsampledDepth) {
    EXPECT_STREQ(ShadowBenchmark::filterName(0), "None");
    EXPECT_STREQ(ShadowBenchmark::filterName(1), "Hard");
    EXPECT_STREQ(ShadowBenchmark::filterName(2), "PCF2x2");
    EXPECT_STREQ(ShadowBenchmark::filterName(4), "PCF3x3");
    EXPECT_STREQ(ShadowBenchmark::filterName(6), "Mixed");
}

TEST(ShadowBenchmark, KeepsDelayedAndOutOfOrderResultsInsideTheMeasuredInterval) {
    Samples samples;
    RenderStats::Frame frame;
    for (uint64_t id = 100; id <= 102; ++id) {
        frame.frameNumber = id;
        ASSERT_TRUE(samples.measure(frame));
    }
    EXPECT_TRUE(samples.collect({}, true));
    EXPECT_TRUE(samples.collect({99, 1, 0, 0, 7, 7}, true)); // Previous scenario or warm-up.
    EXPECT_TRUE(samples.collect({101, 1, 1, 1, 3, 4}, true));
    EXPECT_TRUE(samples.collect({100, 1, 1, 1, 4, 5}, true));
    EXPECT_TRUE(samples.collect({103, 1, 1, 1, 5, 6}, true)); // Drain frame.
    EXPECT_EQ(samples.missing(), 1u);
    EXPECT_FALSE(samples.collect({101, 1, 1, 1, 3, 4}, true));
    EXPECT_TRUE(samples.collect({102, 1, 1, 1, 6, 7}, true));
    EXPECT_EQ(samples.missing(), 0u);
    EXPECT_EQ(samples.forward, (std::vector<double>{4, 5, 7}));
}

TEST(ShadowBenchmark, RejectsInconsistentPassesAndInvalidFrames) {
    Samples samples;
    RenderStats::Frame frame;
    frame.frameNumber = 8;
    ASSERT_TRUE(samples.measure(frame));
    frame.frameNumber = 10;
    EXPECT_FALSE(samples.measure(frame));
    EXPECT_FALSE(samples.collect({8, 1, 1, 1, 3, 4}, false));
    EXPECT_FALSE(samples.collect({8, 1, 0, 0, 3, 3}, true));
    EXPECT_FALSE(samples.collect({8, 2, 0, 0, 3, 3}, false));
    EXPECT_FALSE(samples.collect({8, 1, 0, 0, 3, 0}, false));
    EXPECT_EQ(samples.missing(), 1u);
    EXPECT_TRUE(samples.collect({8, 1, 0, 0, 3, 3}, false));
    EXPECT_EQ(samples.missing(), 0u);
}

TEST(ShadowBenchmark, ReportsMedianAndNearestRanks) {
    std::vector<double> values;
    for (int i = 100; i >= 1; --i) {
        values.push_back(i);
    }
    const auto stats = ShadowBenchmark::summarize(values);
    EXPECT_DOUBLE_EQ(stats.mean, 50.5);
    EXPECT_DOUBLE_EQ(stats.median, 50.5);
    EXPECT_DOUBLE_EQ(stats.p95, 95.);
    EXPECT_DOUBLE_EQ(stats.p99, 99.);
    values = {0.25};
    EXPECT_DOUBLE_EQ(ShadowBenchmark::summarize(values).p99, 0.25);
}

} // namespace
