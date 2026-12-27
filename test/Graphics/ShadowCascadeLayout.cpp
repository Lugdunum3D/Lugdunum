#include <gtest/gtest.h>
#include <cmath>
#include <limits>
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/Render/ShadowCascade.hpp>

namespace lug {
namespace Graphics {
namespace Render {
namespace {

TEST(ShadowSplits, ReproducesSponzaBoundariesAndSharesTheOutgoingBand) {
    DirectionalShadowSettings settings;
    settings.cascadeCount = 3;
    const auto layout = ShadowCascadeLayout::compute(0.05f, 100.f, settings);
    ASSERT_EQ(layout.count, 3u);
    const auto& splits = layout.intervals;
    EXPECT_FLOAT_EQ(splits[0].nearDepth, 0.05f);
    EXPECT_NEAR(splits[0].farDepth, 5.227525f, 1e-5f);
    EXPECT_NEAR(splits[1].farDepth, 11.786780f, 1e-5f);
    EXPECT_FLOAT_EQ(splits[2].farDepth, 30.f);
    EXPECT_NEAR(layout.coverageNear(1), 4.709772f, 1e-5f);
    EXPECT_NEAR(layout.coverageNear(2), 11.130854f, 1e-5f);
    EXPECT_FLOAT_EQ(splits[2].blendStart, splits[2].farDepth);
}

TEST(ShadowSplits, SeparatesLinearLogarithmicAndOrthographicDepths) {
    DirectionalShadowSettings settings;
    settings.cascadeCount = 3;
    settings.maxDistance = 100.f;
    settings.splitLambda = 1.f;
    const auto logarithmic = ShadowCascadeLayout::compute(1.f, 64.f, settings);
    ASSERT_EQ(logarithmic.count, 3u);
    EXPECT_FLOAT_EQ(logarithmic.intervals[0].farDepth, 4.f);
    EXPECT_FLOAT_EQ(logarithmic.intervals[1].farDepth, 16.f);
    EXPECT_FLOAT_EQ(logarithmic.intervals[2].farDepth, 64.f);

    const auto ortho = ShadowCascadeLayout::compute(0.f, 60.f, settings, true);
    ASSERT_EQ(ortho.count, 3u);
    EXPECT_FLOAT_EQ(ortho.intervals[0].farDepth, 20.f);
    EXPECT_FLOAT_EQ(ortho.intervals[1].farDepth, 40.f);

    settings.splitLambda = 0.f;
    const auto uniform = ShadowCascadeLayout::compute(1.f, 64.f, settings);
    ASSERT_EQ(uniform.count, 3u);
    EXPECT_FLOAT_EQ(uniform.intervals[0].farDepth, 22.f);
    EXPECT_FLOAT_EQ(uniform.intervals[1].farDepth, 43.f);
}

TEST(ShadowSplits, KeepsContiguousIntervalsAndExactEndpointsAcrossScales) {
    DirectionalShadowSettings settings;
    for (uint8_t count = 1; count <= MaxShadowCascades; ++count) {
        settings.cascadeCount = count;
        for (float nearDepth : {1e-20f, 0.0001f, 0.05f, 1.f, 29.f}) {
            for (float lambda : {0.f, 0.5f, 0.95f, 1.f}) {
                settings.splitLambda = lambda;
                for (float blend : {0.f, 0.1f, 1.f}) {
                    settings.transitionFraction = blend;
                    const auto layout = ShadowCascadeLayout::compute(nearDepth, 100.f, settings);
                    ASSERT_EQ(layout.count, count);
                    EXPECT_EQ(layout.coverageNear(0), nearDepth);
                    float previous = nearDepth;
                    for (uint8_t i = 0; i < count; ++i) {
                        const auto& s = layout.intervals[i];
                        EXPECT_EQ(s.nearDepth, previous);
                        EXPECT_LT(previous, s.farDepth);
                        EXPECT_GE(s.blendStart, previous);
                        EXPECT_LE(s.blendStart, s.farDepth);
                        if (!blend || i + 1 == count) {
                            EXPECT_EQ(s.blendStart, s.farDepth);
                        } else if (blend == 1.f) {
                            EXPECT_EQ(s.blendStart, s.nearDepth);
                        }
                        if (i + 1 < count) {
                            EXPECT_EQ(layout.coverageNear(i + 1), s.blendStart);
                            EXPECT_NEAR(s.farDepth - s.blendStart, (s.farDepth - previous) * blend, 3e-6f);
                        }
                        previous = s.farDepth;
                    }
                    EXPECT_EQ(previous, settings.maxDistance);
                }
            }
        }
    }
}

TEST(ShadowSplits, RejectsInvalidAndCollapsedRanges) {
    DirectionalShadowSettings settings;
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const auto inf = std::numeric_limits<float>::infinity();
    for (float invalid : {-1.f, 1.01f, nan, inf}) {
        settings.splitLambda = invalid;
        EXPECT_EQ(ShadowCascadeLayout::compute(1.f, 10.f, settings).count, 0u);
        settings.splitLambda = 0.5f;
        settings.transitionFraction = invalid;
        EXPECT_EQ(ShadowCascadeLayout::compute(1.f, 10.f, settings).count, 0u);
        settings.transitionFraction = 0.1f;
    }
    for (float invalid : {-1.f, 0.f, 10.f, nan, inf}) {
        EXPECT_EQ(ShadowCascadeLayout::compute(invalid, 10.f, settings).count, 0u);
    }
    for (float invalid : {0.f, 1.f, nan, inf}) {
        EXPECT_EQ(ShadowCascadeLayout::compute(1.f, invalid, settings).count, 0u);
        settings.maxDistance = invalid;
        EXPECT_EQ(ShadowCascadeLayout::compute(1.f, 10.f, settings).count, 0u);
        settings.maxDistance = 30.f;
    }
    settings.cascadeCount = 0;
    EXPECT_EQ(ShadowCascadeLayout::compute(1.f, 10.f, settings).count, 0u);
    settings.cascadeCount = MaxShadowCascades + 1;
    EXPECT_EQ(ShadowCascadeLayout::compute(1.f, 10.f, settings).count, 0u);
    settings.cascadeCount = 2;
    EXPECT_EQ(ShadowCascadeLayout::compute(1.f, std::nextafter(1.f, 2.f), settings).count, 0u);
}

} // namespace
} // Render
} // Graphics
} // lug
