#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace {

// The receiver lies between centers (1, 1) and (2, 2). The union of the
// neighboring 3x3 kernels fits in this block, including sub-texel positions.
using DepthBlock = std::array<std::array<float, 4>, 4>;

double referencePcf(const DepthBlock& depth, float receiver, double s, double t) {
    // Interpolate two adjacent [1, 2, 1] kernels independently on each axis.
    const double u[] = {1 - s, 2 - s, 1 + s, s};
    const double v[] = {1 - t, 2 - t, 1 + t, t};
    double sum = 0;
    for (unsigned y = 0; y < 4; ++y) {
        for (unsigned x = 0; x < 4; ++x) {
            if (receiver <= depth[y][x]) {
                sum += u[x] * v[y];
            }
        }
    }
    return sum / 16;
}

// Ideal bilinear comparison sampler. Interpolate the four test results.
float bilinearPcf(const DepthBlock& depth, float receiver, unsigned x, unsigned y, float s, float t) {
    const auto row = [&](unsigned j) {
        return (1.f - s) * (receiver <= depth[j][x]) + s * (receiver <= depth[j][x + 1]);
    };
    return (1.f - t) * row(y) + t * row(y + 1);
}

// Group the four weights per axis into two bilinear samples (Castano).
float groupedPcf(const DepthBlock& depth, float receiver, float s, float t) {
    const float u0 = 3.f - 2.f * s;
    const float u1 = 1.f + 2.f * s;
    const float v0 = 3.f - 2.f * t;
    const float v1 = 1.f + 2.f * t;
    const float x0 = (2.f - s) / u0;
    const float x1 = s / u1;
    const float y0 = (2.f - t) / v0;
    const float y1 = t / v1;
    return (u0 * v0 * bilinearPcf(depth, receiver, 0, 0, x0, y0) +
            u1 * v0 * bilinearPcf(depth, receiver, 2, 0, x1, y0) +
            u0 * v1 * bilinearPcf(depth, receiver, 0, 2, x0, y1) +
            u1 * v1 * bilinearPcf(depth, receiver, 2, 2, x1, y1)) / 16.f;
}

TEST(ShadowFilter, ComparesBeforeInterpolatingAndIncludesEqualDepth) {
    DepthBlock depth{};
    depth[1] = depth[2] = {{0.25f, 0.25f, 0.75f, 0.75f}};
    EXPECT_FLOAT_EQ(bilinearPcf(depth, 0.6f, 1, 1, 0.5f, 0.5f), 0.5f);
    EXPECT_FLOAT_EQ(bilinearPcf(depth, 0.25f, 1, 1, 0.5f, 0.5f), 1.f);
    EXPECT_FLOAT_EQ(bilinearPcf(depth, 0.8f, 1, 1, 0.5f, 0.5f), 0.f);
}

TEST(ShadowFilter, FourBilinearSamplesMatchEveryCoefficientOfTheReference) {
    // Isolate each coefficient. At a fixed phase any visibility mask is a sum
    // of these masks, so asymmetric patterns and the extreme taps are covered.
    double maxError = 0;
    for (unsigned i = 0; i < 16; ++i) {
        DepthBlock depth{};
        depth[i / 4][i % 4] = 1.f;
        for (unsigned y = 0; y <= 32; ++y) {
            for (unsigned x = 0; x <= 32; ++x) {
                const float s = x / 32.f;
                const float t = y / 32.f;
                const double expected = referencePcf(depth, 0.5f, s, t);
                const float actual = groupedPcf(depth, 0.5f, s, t);
                ASSERT_NEAR(actual, expected, 1e-6) << "texel " << i << " at " << s << ", " << t;
                maxError = (std::max)(maxError, std::abs(actual - expected));
            }
        }
    }
    RecordProperty("maxAbsoluteError", (testing::Message() << maxError).GetString());
}

TEST(ShadowFilter, PreservesConstantVisibilityAndSmoothsEdges) {
    DepthBlock depth{};
    for (auto& row : depth) {
        row = {{0.25f, 0.25f, 0.75f, 0.75f}};
    }
    for (unsigned i = 0; i <= 20; ++i) {
        const float s = i / 20.f;
        EXPECT_NEAR(groupedPcf(depth, 0.25f, s, 1.f - s), 1.f, 1e-6f);
        EXPECT_FLOAT_EQ(groupedPcf(depth, 1.f, s, 1.f - s), 0.f);
        EXPECT_NEAR(groupedPcf(depth, 0.5f, s, 0.3f), 0.25f + 0.5f * s, 1e-6f);
    }
}

TEST(ShadowFilter, HandlesDiagonalEdgesAndCheckerboardsBetweenCenters) {
    DepthBlock diagonal{};
    DepthBlock checker{};
    for (unsigned y = 0; y < 4; ++y) {
        for (unsigned x = 0; x < 4; ++x) {
            diagonal[y][x] = x < y ? 0.25f : 0.75f;
            checker[y][x] = (x + y) % 2 ? 0.25f : 0.75f;
        }
    }
    for (float s : {0.f, 0.1f, 0.5f, 0.95f, 1.f}) {
        for (float t : {0.f, 0.3f, 0.5f, 0.8f, 1.f}) {
            EXPECT_NEAR(groupedPcf(diagonal, 0.5f, s, t), referencePcf(diagonal, 0.5f, s, t), 1e-6);
            EXPECT_NEAR(groupedPcf(checker, 0.5f, s, t), 0.5f, 1e-6f);
        }
    }
}

TEST(ShadowFilter, CannotRecoverAnOccluderThatMissedAllTexelCenters) {
    // A bar centered halfway between columns 1 and 2, then one centered on column 1.
    const auto visibility = [](float center, float width) {
        DepthBlock depth{};
        for (auto& row : depth) {
            for (unsigned x = 0; x < 4; ++x) {
                row[x] = std::abs(x - center) < width * 0.5f ? 0.25f : 0.75f;
            }
        }
        return referencePcf(depth, 0.5f, center - 1.f, 0.5f);
    };
    EXPECT_DOUBLE_EQ(visibility(1.5f, 0.5f), 1.0);
    EXPECT_DOUBLE_EQ(visibility(1.f, 0.5f), 0.5);
    EXPECT_DOUBLE_EQ(visibility(1.f, 1.f), 0.5);
    EXPECT_DOUBLE_EQ(visibility(1.5f, 2.f), 0.25);
}

} // namespace
