#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <lug/Graphics/Render/ShadowCascade.hpp>
#include <lug/Graphics/Vulkan/Render/BufferPool/LightData.hpp>
#include <lug/Math/Geometry/Transform.hpp>

namespace lug {
namespace Graphics {
namespace {

using Render::ShadowFilter;
using Vulkan::Render::BufferPool::makeShadowData;

Render::DirectionalShadowCascades fitCascades(uint8_t count, float transition = 0.1f) {
    Render::DirectionalShadowSettings settings;
    settings.cascadeCount = count;
    settings.transitionFraction = transition;
    Render::DirectionalShadowCascades result;
    result.layout = Render::ShadowCascadeLayout::compute(0.05f, 100.f, settings);
    const auto projection = Math::Geometry::perspective(Math::Geometry::radians(65.f), 16.f / 9.f, 0.05f, 100.f);
    const auto world = Math::Geometry::translate<float>({8.5f, 1.55f, -0.3f});
    for (uint8_t i = 0; i < result.layout.count; ++i) {
        result.layers[i] = Render::ShadowCascade::fit(world, projection, result.layout.coverageNear(i),
            result.layout.intervals[i].farDepth, {-0.45f, -1.f, 0.12f}, 1024);
        result.layers[i].depthBiasTexels = 0.25f * (i + 1);
    }
    return result;
}

// Independent CPU reference for the camera-depth intervals consumed by the PBR shader.
int cascadeAtDepth(const Vulkan::Render::BufferPool::ShadowData& data, float depth) {
    if (!data.cascadeCount || depth < data.splitNear || depth > data.splitFar[data.cascadeCount - 1]) {
        return -1;
    }
    const auto first = data.splitFar.begin();
    const auto last = first + data.cascadeCount - 1;
    return static_cast<int>(std::upper_bound(first, last, depth) - first);
}

TEST(ShadowUniform, AssignsInteriorBoundariesToTheNextCascadeAndIncludesTheLastPlane) {
    EXPECT_EQ(cascadeAtDepth({}, 0.f), -1);
    for (uint8_t count = 1; count <= Render::MaxShadowCascades; ++count) {
        const auto cascades = fitCascades(count);
        const auto data = makeShadowData(cascades, 0, 2, ShadowFilter::PCF3x3);
        ASSERT_EQ(data.cascadeCount, count);
        EXPECT_EQ(cascadeAtDepth(data, std::nextafter(data.splitNear, 0.f)), -1);
        for (int i = 0; i < count; ++i) {
            const auto& interval = cascades.layout.intervals[i];
            const int next = i + 1 == count ? -1 : i + 1;
            EXPECT_EQ(cascadeAtDepth(data, interval.nearDepth), i);
            EXPECT_EQ(cascadeAtDepth(data, interval.blendStart), i);
            EXPECT_EQ(cascadeAtDepth(data, std::nextafter(interval.farDepth, 0.f)), i);
            EXPECT_EQ(cascadeAtDepth(data, interval.farDepth), next == -1 ? i : next);
            EXPECT_EQ(cascadeAtDepth(data, std::nextafter(interval.farDepth, 100.f)), next);
        }
    }
}

// Evaluate the uploaded band independently of the GLSL implementation.
float nextCascadeWeight(const Vulkan::Render::BufferPool::ShadowData& data, float depth) {
    const int layer = cascadeAtDepth(data, depth);
    if (layer < 0 || static_cast<uint32_t>(layer + 1) >= data.cascadeCount) {
        return 0.f;
    }
    const float start = data.blendStart[layer];
    const float width = data.splitFar[layer] - start;
    if (width <= 0.f || depth <= start) {
        return 0.f;
    }
    const float t = (depth - start) / width;
    return t * t * (3.f - 2.f * t);
}

TEST(ShadowUniform, BlendsOnlyInsideTheOverlapAndMeetsTheNextCascadeAtTheSplit) {
    for (uint8_t count = 2; count <= Render::MaxShadowCascades; ++count) {
        for (float fraction : {0.05f, 0.1f, 0.2f, 1.f}) {
            const auto cascades = fitCascades(count, fraction);
            const auto data = makeShadowData(cascades, 0, 2, ShadowFilter::PCF3x3);
            ASSERT_EQ(data.cascadeCount, count);
            for (int i = 0; i + 1 < count; ++i) {
                const auto& slice = cascades.layout.intervals[i];
                const float end = slice.farDepth;
                const float width = fraction * (end - slice.nearDepth);
                EXPECT_FLOAT_EQ(data.blendStart[i], cascades.layers[i + 1].splitNear);
                EXPECT_FLOAT_EQ(nextCascadeWeight(data, slice.nearDepth), 0.f);
                EXPECT_FLOAT_EQ(nextCascadeWeight(data, data.blendStart[i]), 0.f);
                EXPECT_NEAR(nextCascadeWeight(data, end - 0.75f * width), 0.15625f, 1e-5f);
                EXPECT_NEAR(nextCascadeWeight(data, end - 0.50f * width), 0.5f, 1e-5f);
                EXPECT_NEAR(nextCascadeWeight(data, end - 0.25f * width), 0.84375f, 1e-5f);
                EXPECT_NEAR(nextCascadeWeight(data, std::nextafter(end, 0.f)), 1.f, 1e-6f);
                EXPECT_EQ(cascadeAtDepth(data, end), i + 1);
                EXPECT_FLOAT_EQ(nextCascadeWeight(data, end), 0.f);
            }
        }
    }
}

TEST(ShadowUniform, SkipsEmptyBandsAndTheLastCascade) {
    EXPECT_FLOAT_EQ(nextCascadeWeight({}, 1.f), 0.f);
    for (uint8_t count = 1; count <= Render::MaxShadowCascades; ++count) {
        const auto hard = makeShadowData(fitCascades(count, 0.f), 0, 2, ShadowFilter::Hard);
        const auto full = makeShadowData(fitCascades(count, 1.f), 0, 2, ShadowFilter::PCF2x2);
        ASSERT_EQ(hard.cascadeCount, count);
        ASSERT_EQ(full.cascadeCount, count);
        for (uint8_t i = 0; i < count; ++i) {
            EXPECT_FLOAT_EQ(nextCascadeWeight(hard, std::nextafter(hard.splitFar[i], 0.f)), 0.f);
            EXPECT_FLOAT_EQ(nextCascadeWeight(hard, hard.splitFar[i]), 0.f);
        }
        const float far = full.splitFar[count - 1];
        EXPECT_FLOAT_EQ(nextCascadeWeight(full, std::nextafter(far, 0.f)), 0.f);
        EXPECT_FLOAT_EQ(nextCascadeWeight(full, far), 0.f);
        EXPECT_FLOAT_EQ(nextCascadeWeight(full, far + 1.f), 0.f);
    }
}

TEST(ShadowUniform, PacksEveryActiveProjectionAndItsOwnBias) {
    for (uint8_t count = 1; count <= Render::MaxShadowCascades; ++count) {
        const auto cascades = fitCascades(count);
        const auto data = makeShadowData(cascades, 1, 2, ShadowFilter::PCF3x3);
        ASSERT_EQ(data.cascadeCount, count);
        EXPECT_EQ(data.lightIndex, 1);
        EXPECT_EQ(data.filterMode, 2u);
        EXPECT_FLOAT_EQ(data.splitNear, 0.05f);
        EXPECT_FLOAT_EQ(data.splitFar[count - 1], 30.f);
        for (uint8_t i = 0; i < count; ++i) {
            const auto& layer = cascades.layers[i];
            EXPECT_EQ(data.lightViewProjection[i], layer.projection * layer.view);
            EXPECT_FLOAT_EQ(data.splitFar[i], cascades.layout.intervals[i].farDepth);
            EXPECT_FLOAT_EQ(data.blendStart[i], cascades.layout.intervals[i].blendStart);
            EXPECT_FLOAT_EQ(data.depthBias[i], layer.getNormalizedDepthBias());
            EXPECT_GT(data.depthBias[i], 0.f);
        }
        for (auto i = count; i < Render::MaxShadowCascades; ++i) {
            EXPECT_FLOAT_EQ(data.splitFar[i], 0.f);
            EXPECT_FLOAT_EQ(data.blendStart[i], 0.f);
            EXPECT_FLOAT_EQ(data.depthBias[i], 0.f);
        }
    }
}

TEST(ShadowUniform, KeepsLogicalSplitsWhenTheFittedSlicesOverlap) {
    const auto cascades = fitCascades(3);
    const auto data = makeShadowData(cascades, 0, 2, ShadowFilter::PCF2x2);
    EXPECT_EQ(data.filterMode, 1u);
    EXPECT_NEAR(data.splitFar[0], 5.227525f, 1e-5f);
    EXPECT_NEAR(data.blendStart[0], 4.709772f, 1e-5f);
    EXPECT_FLOAT_EQ(data.blendStart[0], cascades.layers[1].splitNear);
    EXPECT_FLOAT_EQ(data.blendStart[2], data.splitFar[2]);

    const auto hard = makeShadowData(fitCascades(3, 0.f), 0, 2, ShadowFilter::Hard);
    EXPECT_EQ(hard.filterMode, 0u);
    EXPECT_EQ(hard.splitFar, data.splitFar);
    EXPECT_EQ(hard.blendStart, hard.splitFar);
}

TEST(ShadowUniform, HardSplitsKeepTheFittedOverlapAndOnlyDisableInterpolation) {
    for (uint8_t count = 1; count <= Render::MaxShadowCascades; ++count) {
        const auto cascades = fitCascades(count);
        const auto blended = makeShadowData(cascades, 0, 2, ShadowFilter::PCF3x3);
        const auto hard = makeShadowData(cascades, 0, 2, ShadowFilter::PCF3x3, Render::ShadowDebugMode::Normal, false);
        ASSERT_EQ(hard.cascadeCount, count);
        EXPECT_EQ(hard.filterMode, 2u);
        EXPECT_EQ(hard.lightViewProjection, blended.lightViewProjection);
        EXPECT_EQ(hard.depthBias, blended.depthBias);
        EXPECT_EQ(hard.splitFar, blended.splitFar);
        EXPECT_EQ(hard.blendStart, hard.splitFar);
        for (int i = 0; i + 1 < count; ++i) {
            const float middle = (blended.blendStart[i] + blended.splitFar[i]) * 0.5f;
            EXPECT_LT(cascades.layers[i + 1].splitNear, middle);
            EXPECT_NEAR(nextCascadeWeight(blended, middle), 0.5f, 1e-5f);
            EXPECT_FLOAT_EQ(nextCascadeWeight(hard, middle), 0.f);
            EXPECT_EQ(cascadeAtDepth(hard, middle), i);
            EXPECT_EQ(cascadeAtDepth(hard, hard.splitFar[i]), i + 1);
        }
    }
}

TEST(ShadowUniform, DebugOnlyAffectsTheBatchThatSamplesTheSun) {
    using Mode = Render::ShadowDebugMode;
    const auto cascades = fitCascades(3);
    const auto normal = makeShadowData(cascades, 1, 2, ShadowFilter::PCF3x3);
    EXPECT_EQ(normal.debugMode, 0u);
    for (auto mode : {Mode::Cascades, Mode::Transitions}) {
        const auto data = makeShadowData(cascades, 1, 2, ShadowFilter::PCF3x3, mode);
        EXPECT_EQ(data.debugMode, mode == Mode::Cascades ? 1u : 2u);
        EXPECT_EQ(data.splitFar, normal.splitFar);
        EXPECT_EQ(data.blendStart, normal.blendStart);
        EXPECT_EQ(data.depthBias, normal.depthBias);
        EXPECT_EQ(data.filterMode, normal.filterMode);
        EXPECT_EQ(makeShadowData(cascades, -1, 2, ShadowFilter::PCF3x3, mode).debugMode, 0u);
        EXPECT_EQ(makeShadowData({}, 0, 2, ShadowFilter::PCF3x3, mode).debugMode, 0u);
    }
}

TEST(ShadowUniform, MissingOrInvalidLayersDisableTheEntireBlock) {
    const auto disabled = [](const Render::DirectionalShadowCascades& cascades) {
        const auto data = makeShadowData(cascades, 0, 2, ShadowFilter::PCF3x3);
        EXPECT_EQ(data.lightIndex, -1);
        EXPECT_EQ(data.cascadeCount, 0u);
        EXPECT_FLOAT_EQ(data.splitFar[0], 0.f);
    };
    disabled({});
    auto cascades = fitCascades(4);
    cascades.layout.count = Render::MaxShadowCascades + 1;
    disabled(cascades);
    cascades.layout.count = 4;
    cascades.error = Render::DirectionalShadowCascades::Error::InvalidProjection;
    disabled(cascades);
    cascades.error = Render::DirectionalShadowCascades::Error::None;
    cascades.layers[3].mapResolution = 0;
    disabled(cascades);
    cascades.layers[3] = {};
    disabled(cascades);
}

TEST(ShadowUniform, ValidatesTheSunAgainstTheUploadedLightCount) {
    const auto cascades = fitCascades(4);
    for (int32_t index : {-1, 129, 130}) {
        const auto data = makeShadowData(cascades, index, 129, ShadowFilter::Hard);
        EXPECT_EQ(data.lightIndex, -1);
        EXPECT_EQ(data.cascadeCount, 0u);
    }
    EXPECT_EQ(makeShadowData(cascades, 0, 0, ShadowFilter::Hard).lightIndex, -1);
    const auto last = makeShadowData(cascades, 128, 129, ShadowFilter::Hard);
    EXPECT_EQ(last.lightIndex, 128);
    EXPECT_EQ(last.cascadeCount, 4u);
}

TEST(ForwardLights, CapacityRespectsTheStorageRangeWithoutTruncation) {
    using Vulkan::Render::BufferPool::lightCapacity;
    constexpr uint32_t limit = 16 + 64 * 1024;
    EXPECT_EQ(lightCapacity(0, limit), 1u);
    EXPECT_EQ(lightCapacity(1, 79), 0u);
    EXPECT_EQ(lightCapacity(1, 80), 1u);
    EXPECT_GE(lightCapacity(819, limit), 819u);
    EXPECT_GE(lightCapacity(820, limit), 820u);
    EXPECT_EQ(lightCapacity(1024, limit), 1024u);
    EXPECT_EQ(lightCapacity(1025, limit), 0u);
    EXPECT_EQ(lightCapacity(SIZE_MAX, UINT32_MAX), 0u);
}

} // namespace
} // Graphics
} // lug
