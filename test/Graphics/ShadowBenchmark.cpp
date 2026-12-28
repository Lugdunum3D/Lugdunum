#include <gtest/gtest.h>
#include "ShadowBenchmark.hpp"
#include <limits>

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

TEST(ShadowBenchmark, CascadeMatrixHasOneReferenceAndTwelveDepthOnlyCases) {
    unsigned disabled = 0;
    unsigned seen[3][4]{};
    for (auto test : ShadowBenchmark::cascadeCases) {
        const auto settings = test.settings(100.f);
        EXPECT_FALSE(settings.samplingEnabled);
        EXPECT_EQ(test.filterMask(), 0u);
        EXPECT_FLOAT_EQ(settings.maxDistance, 100.f);
        EXPECT_FLOAT_EQ(settings.splitLambda, 0.5f);
        EXPECT_FLOAT_EQ(settings.transitionFraction, 0.1f);
        if (!test.resolution) {
            EXPECT_FALSE(settings.enabled);
            ++disabled;
            continue;
        }
        EXPECT_TRUE(settings.enabled);
        ASSERT_TRUE(settings.resolution == 1024 || settings.resolution == 1536 || settings.resolution == 2048);
        ASSERT_GE(settings.cascadeCount, 1u);
        ASSERT_LE(settings.cascadeCount, 4u);
        ++seen[(settings.resolution - 1024) / 512][settings.cascadeCount - 1];
    }
    EXPECT_EQ(disabled, 1u);
    for (const auto& sizes : seen) {
        for (auto occurrences : sizes) {
            EXPECT_EQ(occurrences, 1u);
        }
    }
}

TEST(ShadowBenchmark, SamplingCoversFiveMatchedConfigurationsWithoutDuplicateBaselines) {
    unsigned total = 0, disabled = 0;
    for (const auto& test : ShadowBenchmark::samplingCases) {
        ++total;
        const auto settings = test.settings(30.f);
        if (!test.resolution) {
            ++disabled;
            EXPECT_STREQ(test.name(), "Disabled");
            EXPECT_FALSE(settings.enabled);
            EXPECT_FALSE(settings.samplingEnabled);
            continue;
        }
        EXPECT_TRUE(settings.enabled);
        EXPECT_TRUE(settings.stabilize);
        EXPECT_EQ(settings.filter, ShadowBenchmark::Filter::PCF3x3);
        EXPECT_EQ(settings.samplingEnabled, test.sampling);
        EXPECT_EQ(settings.blendEnabled, test.blendEnabled);
        EXPECT_FLOAT_EQ(settings.transitionFraction, 0.1f);
        EXPECT_FLOAT_EQ(settings.splitLambda, 0.5f);
        EXPECT_FLOAT_EQ(settings.depthBias, 0.25f);
        EXPECT_FLOAT_EQ(settings.slopeBias, 1.f);
        EXPECT_FLOAT_EQ(test.settings(100.f).maxDistance, 100.f);
    }
    EXPECT_EQ(total, 15u);
    EXPECT_EQ(disabled, 1u);
    struct Target { uint32_t size, count; };
    for (auto target : {Target{2048, 1}, Target{1024, 3}, Target{1024, 4}, Target{1536, 3}, Target{2048, 3}}) {
        unsigned depth = 0, hard = 0, blended = 0;
        for (const auto& test : ShadowBenchmark::samplingCases) {
            if (test.resolution != target.size || test.cascadeCount != target.count) {
                continue;
            }
            if (!test.sampling) {
                EXPECT_STREQ(test.name(), "DepthOnly");
                ++depth;
            } else if (test.blendEnabled) {
                EXPECT_STREQ(test.name(), "Blended");
                ++blended;
            } else {
                EXPECT_STREQ(test.name(), "HardSplit");
                ++hard;
            }
        }
        EXPECT_EQ(depth, 1u);
        EXPECT_EQ(hard, 1u);
        EXPECT_EQ(blended, target.count > 1 ? 1u : 0u);
    }
}

TEST(ShadowBenchmark, RejectsUnexpectedSamplingOrBlendBandsEvenWithTheRightDrawCount) {
    const auto hard = ShadowBenchmark::hardSplit(2048, 3);
    const auto blended = ShadowBenchmark::blended(2048, 3);
    lug::Graphics::Render::DirectionalShadowCascades cascades;
    RenderStats::Frame frame;
    cascades.layout.count = 3;
    frame.shadowLayers = frame.shadowMaps.emptyLayers = 3;
    frame.shadowMaps.allocatedBytes = 1u << 26;
    for (unsigned i = 0; i < 3; ++i) {
        cascades.layers[i].mapResolution = 2048;
    }
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(hard, cascades, frame));
    frame.shadowFilterMask = 1; // Fallback to unfiltered comparisons.
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(hard, cascades, frame));
    frame.shadowFilterMask = 4;
    EXPECT_TRUE(ShadowBenchmark::matchesCascades(hard, cascades, frame));
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(blended, cascades, frame));
    frame.shadowMaps.blendBands = 2;
    EXPECT_TRUE(ShadowBenchmark::matchesCascades(blended, cascades, frame));
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(hard, cascades, frame));
    ++frame.guiDrawCalls;
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(blended, cascades, frame));
}

TEST(ShadowBenchmark, DistinguishesEmptyDepthLayersFromMissingTargets) {
    lug::Graphics::Render::DirectionalShadowCascades cascades;
    RenderStats::Frame frame;
    const auto test = ShadowBenchmark::depthOnly(1024, 2);
    EXPECT_TRUE(ShadowBenchmark::matchesCascades({0, false}, cascades, frame));
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(test, cascades, frame));
    cascades.layout.count = 2;
    cascades.layers[0].mapResolution = cascades.layers[1].mapResolution = 1024;
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(test, cascades, frame)); // Allocation failed.
    frame.shadowLayers = frame.shadowMaps.emptyLayers = 2;
    frame.shadowMaps.allocatedBytes = 1u << 24;
    EXPECT_TRUE(ShadowBenchmark::matchesCascades(test, cascades, frame));
    EXPECT_FALSE(ShadowBenchmark::matchesCascades({0, false}, cascades, frame));
    cascades.layers[1].mapResolution = 2048;
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(test, cascades, frame));
}

TEST(ShadowBenchmark, ChecksPerLayerSelectionAndDrawsAfterMaterialFiltering) {
    lug::Graphics::Render::DirectionalShadowCascades cascades;
    RenderStats::Frame frame;
    const auto test = ShadowBenchmark::depthOnly(2048, 2);
    frame.shadowLayers = cascades.layout.count = 2;
    cascades.layers[0].mapResolution = cascades.layers[1].mapResolution = 2048;
    cascades.layers[1].casters.primitiveIndices = {1, 2, 3};
    frame.shadowMaps.allocatedBytes = 1u << 26;
    frame.shadowMaps.emptyLayers = 1;
    frame.shadowMaps.layers[1] = {3, 2};
    frame.shadowDrawCalls = 2;
    EXPECT_TRUE(ShadowBenchmark::matchesCascades(test, cascades, frame));
    frame.shadowFilterMask = 1;
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(test, cascades, frame));
    frame.shadowFilterMask = 0;
    ++frame.shadowDrawCalls;
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(test, cascades, frame));
    --frame.shadowDrawCalls;
    --frame.shadowMaps.layers[1].selectedCasters;
    EXPECT_FALSE(ShadowBenchmark::matchesCascades(test, cascades, frame));
}

RenderStats::Gpu measurement(uint64_t id, uint32_t views, uint32_t shadows, double shadow, double scene, double forward) {
    RenderStats::Gpu gpu{id, views, shadows, shadow, scene, forward};
    gpu.geometryMs = scene;
    gpu.toneMappingMs = 0.25;
    gpu.viewMs = forward + 0.25;
    return gpu;
}

TEST(ShadowBenchmark, ChecksTheCompleteViewBeforeAcceptingDelayedResults) {
    Samples samples;
    RenderStats::Frame frame;
    frame.frameNumber = 52;
    ASSERT_TRUE(samples.measure(frame));
    auto gpu = measurement(52, 1, 0, 0, 3, 3);
    gpu.viewMs = 4.25;
    gpu.resolvePasses = gpu.bloomPasses = 1;
    gpu.bloomMs = 1.;
    gpu.geometryMs = 2.5;
    gpu.resolveMs = 0.5;
    EXPECT_FALSE(samples.collect(gpu, false, false, true));
    EXPECT_FALSE(samples.collect(gpu, false, true, false));
    for (double invalid : {-1., std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        auto bad = gpu;
        bad.toneMappingMs = invalid;
        EXPECT_FALSE(samples.collect(bad, false, true, true));
    }
    auto bad = gpu;
    bad.viewMs = 2.;
    EXPECT_FALSE(samples.collect(bad, false, true, true));
    EXPECT_EQ(samples.missing(), 1u);
    ASSERT_TRUE(samples.collect(gpu, false, true, true));
    EXPECT_EQ(samples.view.front(), 4.25);
    EXPECT_EQ(samples.geometry.front(), 2.5);
    EXPECT_EQ(samples.resolve.front(), 0.5);
    EXPECT_EQ(samples.bloom.front(), 1.);
    EXPECT_EQ(samples.toneMapping.front(), 0.25);
}

TEST(ShadowBenchmark, FourLayersShareOneGpuIntervalPerView) {
    Samples samples;
    RenderStats::Frame frame;
    frame.frameNumber = 31;
    frame.shadowLayers = 4;
    ASSERT_TRUE(samples.measure(frame));
    EXPECT_FALSE(samples.collect(measurement(31, 1, 4, 2, 5, 6), true));
    EXPECT_EQ(samples.missing(), 1u);
    EXPECT_TRUE(samples.collect(measurement(31, 1, 1, 2, 5, 6), true));
    EXPECT_EQ(samples.missing(), 0u);
    EXPECT_DOUBLE_EQ(samples.shadow.front(), 2.);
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
    EXPECT_TRUE(samples.collect(measurement(99, 1, 0, 0, 7, 7), true)); // Previous scenario or warm-up.
    EXPECT_TRUE(samples.collect(measurement(101, 1, 1, 1, 3, 4), true));
    EXPECT_TRUE(samples.collect(measurement(100, 1, 1, 1, 4, 5), true));
    EXPECT_TRUE(samples.collect(measurement(103, 1, 1, 1, 5, 6), true)); // Drain frame.
    EXPECT_EQ(samples.missing(), 1u);
    EXPECT_FALSE(samples.collect(measurement(101, 1, 1, 1, 3, 4), true));
    EXPECT_TRUE(samples.collect(measurement(102, 1, 1, 1, 6, 7), true));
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
    EXPECT_FALSE(samples.collect(measurement(8, 1, 1, 1, 3, 4), false));
    EXPECT_FALSE(samples.collect(measurement(8, 1, 0, 0, 3, 3), true));
    EXPECT_FALSE(samples.collect(measurement(8, 2, 0, 0, 3, 3), false));
    EXPECT_FALSE(samples.collect(measurement(8, 1, 0, 0, 3, 0), false));
    EXPECT_EQ(samples.missing(), 1u);
    EXPECT_TRUE(samples.collect(measurement(8, 1, 0, 0, 3, 3), false));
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
