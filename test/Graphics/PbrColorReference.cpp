#include "PbrColorReference.hpp"
#include <gtest/gtest.h>
#include <limits>

namespace {
using namespace pbr;
static_assert(chart.size() == 16, "Update expected values when the chart layout changes");

TEST(PbrColor, UnormClipsAndPreservesEveryByte) {
    EXPECT_EQ(quantizeUnorm8(-0.1), 0);
    EXPECT_EQ(quantizeUnorm8(0.5), 128);
    EXPECT_EQ(quantizeUnorm8(8.), 255);
    for (int code = 0; code <= 255; ++code) {
        EXPECT_EQ(quantizeUnorm8(code / 255.), code);
    }
}

TEST(PbrColor, ExposureCompensationIsMeasuredInStops) {
    EXPECT_DOUBLE_EQ(applyExposure(0.18, 0.), 0.18);
    EXPECT_DOUBLE_EQ(applyExposure(0.18, 1.), 0.36);
    EXPECT_DOUBLE_EQ(applyExposure(0.18, -1.), 0.09);
    EXPECT_NEAR(applyExposure(1., 0.5), std::sqrt(2.), 1e-14);
    EXPECT_DOUBLE_EQ(applyExposure(8., -2.), 2.);
}

TEST(PbrColor, UnchartedCurveUsesTheHistoricalGainAndWhitePoint) {
    EXPECT_DOUBLE_EQ(uncharted2(0.), 0.);
    EXPECT_NEAR(uncharted2(1.), 0.2206572769953052, 1e-14);
    EXPECT_NEAR(uncharted2(11.2), 0.7251293784387428, 1e-14);
    const auto white = evaluateHdrPipeline(11.2 / 4.5);
    EXPECT_DOUBLE_EQ(white.mapped, 1.);
    EXPECT_EQ(white.sdr, 255);
    const auto unit = evaluateHdrPipeline(1.);
    EXPECT_DOUBLE_EQ(unit.exposed, 4.5);
    EXPECT_NEAR(unit.mapped, 0.7504585241233969, 1e-14);
    EXPECT_NEAR(unit.encoded * 255., 223.805, 0.001);
}

TEST(PbrColor, SrgbUsesTheLinearToeAndBothTransferBreakpoints) {
    EXPECT_DOUBLE_EQ(linearToSrgb(0.), 0.);
    EXPECT_DOUBLE_EQ(srgbToLinear(0.), 0.);
    EXPECT_NEAR(linearToSrgb(0.0031308), 0.040449936, 1e-14);
    EXPECT_NEAR(linearToSrgb(0.0031309), 0.040451177778598, 1e-14);
    EXPECT_NEAR(srgbToLinear(0.04045), 0.003130804953560, 1e-14);
    EXPECT_NEAR(srgbToLinear(0.04046), 0.003131594552689, 1e-14);
    EXPECT_NEAR(linearToSrgb(0.18), 0.4613561295004416, 1e-14);
    EXPECT_NEAR(srgbToLinear(0.5), 0.2140411404822326, 1e-14);
    EXPECT_EQ(quantizeUnorm8(linearToSrgb(0.001)), 3);
    EXPECT_EQ(quantizeUnorm8(gammaEncode(0.001)), 11);
}

TEST(PbrColor, SrgbRoundTripsAllByteCodes) {
    for (int code = 0; code <= 255; ++code) {
        const double encoded = code / 255.;
        const double result = linearToSrgb(srgbToLinear(encoded));
        ASSERT_NEAR(result, encoded, 1e-14) << code;
        ASSERT_EQ(quantizeUnorm8(result), code);
    }
}

TEST(PbrColor, AdditiveCompositionPreservesTheDestinationAndClipsAtWhite) {
    const auto black = evaluateOutput(0., 0.);
    for (int code = 0; code <= 255; ++code) {
        const double stored = code / 255.;
        EXPECT_EQ(compositeUnorm8(black, stored), code);
        const auto source = evaluateOutput(stored, 0.);
        EXPECT_EQ(compositeUnorm8(source, 0.), source.sdr);
    }
    const auto bright = evaluateOutput(1., 0.);
    EXPECT_EQ(compositeUnorm8(bright, 10. / 255.), 234);
    EXPECT_EQ(compositeUnorm8(bright, 64. / 255.), 255);
    EXPECT_EQ(compositeUnorm8(evaluateOutput(8., 0.), 0.), 255);
}

TEST(PbrColor, CompositeUsesStoredBackgroundCodesWithoutAnotherGammaConversion) {
    // Uncovered Materials pixel. The scene and the destination have the same clear.
    EXPECT_EQ(compositeUnorm8(evaluateOutput(3. / 255., 0.), 3. / 255.), 46);
    EXPECT_EQ(compositeUnorm8(evaluateOutput(4. / 255., 0.), 4. / 255.), 53);
    EXPECT_EQ(compositeUnorm8(evaluateOutput(6. / 255., 0.), 6. / 255.), 65);
    // A partially covered pixel contributes its actual resolved background.
    EXPECT_EQ(compositeUnorm8(evaluateOutput(46. / 255., 0.), 2. / 255.), 140);
}

TEST(PbrColor, BothPipelinesStayFiniteAndMonotonic) {
    // Include black, subnormal half-float inputs and the upper FP16 bound.
    for (double ev : {-16., -2., 0., 1., 16.}) {
        for (auto evaluate : {evaluateLegacyPipeline, evaluateHdrPipeline}) {
            auto previous = evaluate(0., ev);
            ASSERT_EQ(previous.encoded, 0.);
            ASSERT_EQ(previous.sdr, 0);
            for (int i = -24 * 128; i <= 16 * 128; ++i) {
                const double x = i == 16 * 128 ? 65504. : std::exp2(i / 128.);
                const auto current = evaluate(x, ev);
                ASSERT_TRUE(std::isfinite(current.stored) && std::isfinite(current.exposed) &&
                            std::isfinite(current.mapped) && std::isfinite(current.encoded)) << x << ", EV " << ev;
                ASSERT_GE(current.encoded, previous.encoded) << x << ", EV " << ev;
                ASSERT_GE(current.sdr, previous.sdr) << x << ", EV " << ev;
                previous = current;
            }
        }
    }
}

// Characterize the old UNORM path independently of the desired HDR behavior.
TEST(PbrLegacy, ChartReproducesTheSceneCeilingAndShadowLoss) {
    constexpr int expected[] = {0, 0, 138, 191, 224, 224, 224, 224, 224, 224, 224};
    for (size_t i = 0; i < 11; ++i) {
        EXPECT_EQ(evaluateLegacyPipeline(chart[i][0]).sdr, expected[i]) << i;
    }
    EXPECT_EQ(evaluateLegacyPipeline(0.001).stored, 0.);
    for (double x : {1., 2., 4., 8.}) {
        EXPECT_EQ(evaluateLegacyPipeline(x).stored, 1.);
        EXPECT_EQ(evaluateLegacyPipeline(x, -2.).sdr, 155);
    }
}

TEST(PbrHdr, ChecksBinary16StorageWithoutClippingOrAllowingAnExtraStep) {
    for (double value : {0., std::ldexp(1., -24), std::ldexp(1., -14), 0.5, 1., 2., 4., 8., 65504.}) {
        EXPECT_TRUE(matchesFp16Storage(value, value));
    }
    EXPECT_TRUE(matchesFp16Storage(0.18, 0.179931640625));
    EXPECT_TRUE(matchesFp16Storage(0.18, 0.1800537109375));
    EXPECT_FALSE(matchesFp16Storage(0.18, 0.18));
    EXPECT_FALSE(matchesFp16Storage(0.18, 0.18017578125));
    EXPECT_FALSE(matchesFp16Storage(0.001, 0.));
    EXPECT_FALSE(matchesFp16Storage(1., 1. - 1. / 2048));
    EXPECT_FALSE(matchesFp16Storage(8., 1.));
    EXPECT_FALSE(matchesFp16Storage(8., std::numeric_limits<double>::infinity()));
    EXPECT_FALSE(matchesFp16Storage(0., std::numeric_limits<double>::quiet_NaN()));
}

TEST(PbrHdr, ChartRetainsHighlightsUntilPresentation) {
    constexpr int expected[] = {0, 14, 138, 191, 224, 231, 240, 249, 254, 255, 255};
    for (size_t i = 0; i < 11; ++i) {
        const auto& patch = chart[i];
        EXPECT_EQ(patch[0], patch[1]);
        EXPECT_EQ(patch[0], patch[2]);
        const auto result = evaluateHdrPipeline(patch[0]);
        EXPECT_EQ(result.stored, patch[0]);
        EXPECT_EQ(result.sdr, expected[i]) << i;
    }
    EXPECT_GT(evaluateHdrPipeline(4.).mapped, 1.);
    EXPECT_GT(evaluateHdrPipeline(8.).encoded, evaluateHdrPipeline(4.).encoded);
    EXPECT_EQ(evaluateHdrPipeline(4., -2.).sdr, 224);
    EXPECT_EQ(evaluateHdrPipeline(8., -2.).sdr, 249);
}

TEST(PbrColor, PrimariesAndMixedPatchesKeepRgbOrder) {
    constexpr int legacy[][3] = {{224, 0, 0}, {0, 224, 0}, {0, 0, 224}, {224, 224, 138}, {0, 224, 224}};
    constexpr int hdr[][3] = {{224, 0, 0}, {0, 224, 0}, {0, 0, 224}, {255, 224, 138}, {14, 249, 255}};
    for (size_t i = 0; i < 5; ++i) {
        for (size_t c = 0; c < 3; ++c) {
            const double value = chart[11 + i][c];
            EXPECT_EQ(evaluateLegacyPipeline(value).sdr, legacy[i][c]) << i << ", channel " << c;
            EXPECT_EQ(evaluateHdrPipeline(value).sdr, hdr[i][c]) << i << ", channel " << c;
        }
    }
}
} // namespace
