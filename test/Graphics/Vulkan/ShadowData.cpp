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
        const auto data = makeShadowData(cascades, 0, ShadowFilter::PCF3x3);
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

TEST(ShadowUniform, PacksEveryActiveProjectionAndItsOwnBias) {
    for (uint8_t count = 1; count <= Render::MaxShadowCascades; ++count) {
        const auto cascades = fitCascades(count);
        const auto data = makeShadowData(cascades, 1, ShadowFilter::PCF3x3);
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
    const auto data = makeShadowData(cascades, 0, ShadowFilter::PCF2x2);
    EXPECT_EQ(data.filterMode, 1u);
    EXPECT_NEAR(data.splitFar[0], 5.227525f, 1e-5f);
    EXPECT_NEAR(data.blendStart[0], 4.709772f, 1e-5f);
    EXPECT_FLOAT_EQ(data.blendStart[0], cascades.layers[1].splitNear);
    EXPECT_FLOAT_EQ(data.blendStart[2], data.splitFar[2]);

    const auto hard = makeShadowData(fitCascades(3, 0.f), 0, ShadowFilter::Hard);
    EXPECT_EQ(hard.filterMode, 0u);
    EXPECT_EQ(hard.splitFar, data.splitFar);
    EXPECT_EQ(hard.blendStart, hard.splitFar);
}

TEST(ShadowUniform, MissingOrInvalidLayersDisableTheEntireBlock) {
    const auto disabled = [](const Render::DirectionalShadowCascades& cascades) {
        const auto data = makeShadowData(cascades, 0, ShadowFilter::PCF3x3);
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

TEST(ShadowUniform, OnlyAcceptsAnIndexLocalToTheLightBatch) {
    const auto cascades = fitCascades(4);
    constexpr int32_t batch = Vulkan::Render::BufferPool::LightsPerBatch;
    for (int32_t index : {-1, batch, batch + 1}) {
        const auto data = makeShadowData(cascades, index, ShadowFilter::Hard);
        EXPECT_EQ(data.lightIndex, -1);
        EXPECT_EQ(data.cascadeCount, 0u);
    }
    const auto last = makeShadowData(cascades, batch - 1, ShadowFilter::Hard);
    EXPECT_EQ(last.lightIndex, batch - 1);
    EXPECT_EQ(last.cascadeCount, 4u);
}

} // namespace
} // Graphics
} // lug
