#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <lug/Graphics/Vulkan/Render/LightGrid.hpp>
#include <lug/Math/Geometry/Transform.hpp>

namespace {
using namespace lug;
using Light = Graphics::Render::Light::Data;
constexpr auto pointType = static_cast<uint32_t>(Graphics::Render::Light::Type::Point);
using Graphics::Vulkan::Render::LightGrid;
const auto perspective = Math::Geometry::perspective(Math::Geometry::radians(90.f), 1.f, 0.05f, 100.f);
const auto identity = Math::Mat4x4f::identity();

bool candidate(const LightGrid& grid, unsigned i, unsigned x, unsigned y, float depth) {
    const auto& h = grid.header;
    const auto z = std::min(h.slices - 1, unsigned(std::log2(depth / h.nearDepth) * h.depthScale));
    const auto xy = y / 64 * h.columns + x / 64;
    return (grid.masks[xy * h.words + i / 32] &
            grid.masks[(h.columns * h.rows + z) * h.words + i / 32] & (1u << (i % 32))) != 0;
}

TEST(LightGrid, KeepsOriginalIndicesAndSeparatesXYFromDepth) {
    std::vector<Light> lights(202);
    for (auto i : {31, 32, 33, 63, 64, 65, 199}) {
        lights[i].type = pointType;
        lights[i].distance = 0.1f;
        lights[i].position = {-2.f, 2.f, -4.f};
    }
    LightGrid grid;
    grid.build(lights, identity, perspective, 0.05f, 100.f, 257, 257);
    ASSERT_EQ(grid.header.words, 7u);
    ASSERT_EQ(grid.masks.size(), (25 + 128) * 7u);
    for (unsigned i = 0; i < lights.size(); ++i) {
        EXPECT_TRUE(candidate(grid, i, 64, 64, 4.f));
        EXPECT_EQ(candidate(grid, i, 64, 190, 4.f), !lights[i].distance);
        EXPECT_EQ(candidate(grid, i, 256, 64, 4.f), !lights[i].distance);
        EXPECT_EQ(candidate(grid, i, 64, 64, 10.f), !lights[i].distance);
    }
    // The last word covers ten indices, but 199 is local and does not reach the last slice.
    EXPECT_EQ(grid.masks.back(), 0x3ffu & ~(1u << (199 % 32)));
}

TEST(LightGrid, ContainsEverySphereTouchingAPixelAcrossTileAndSliceBoundaries) {
    Math::Mat4x4f view = identity;
    view(0, 0) = 0.f; view(0, 2) = 2.f; view(0, 3) = 5.f;
    view(2, 2) = 0.f; view(2, 0) = -1.f; view(2, 3) = 1.f;
    LightGrid grid;
    // Unproject using the known camera above. Offset the sphere centre along
    // each world axis, including behind the eye and beyond the visible edges.
    for (unsigned slice = 0; slice <= 128; ++slice) {
        const float d = 0.05f * std::pow(2000.f, slice / 128.f);
        for (unsigned x : {0u, 63u, 64u, 128u, 192u}) {
            const unsigned y = 192 - x;
            const Math::Vec3f point{1.f + d, d * (1.f - (2*y + 1.f) / 193.f),
                                    (d * ((2*x + 1.f) / 193.f - 1.f) - 5.f) / 2.f};
            std::vector<Light> lights(6);
            for (unsigned i = 0; i < lights.size(); ++i) {
                lights[i].type = pointType;
                lights[i].position = point;
                lights[i].distance = 0.25f;
                lights[i].position(static_cast<uint8_t>(i / 2)) += i % 2 ? 0.25f : -0.25f;
            }
            grid.build(lights, view, perspective, 0.05f, 100.f, 193, 193);
            ASSERT_NE(grid.header.words, 0u);
            for (unsigned i = 0; i < lights.size(); ++i) {
                ASSERT_TRUE(candidate(grid, i, x, y, d)) << slice << "/" << x << "/" << i;
            }
        }
    }
}

TEST(LightGrid, ReusingStorageDoesNotLeakBitsOrTruncateOverBudgetViews) {
    LightGrid grid;
    std::vector<Light> lights(200);
    const auto build = [&](float size, const Math::Mat4x4f& proj) {
        grid.build(lights, identity, proj, 0.05f, 100.f, size, size);
    };
    build(257, perspective);
    EXPECT_EQ(grid.coveredTiles, 25u * 200u);
    lights[0].type = pointType;
    lights[0].position = {0, 0, -90};
    lights[0].distance = 1.f;
    build(257, perspective);
    EXPECT_FALSE(candidate(grid, 0, 128, 128, 1.f));
    EXPECT_LT(grid.coveredTiles, 25u * 200u);
    lights[0].type = static_cast<uint32_t>(Graphics::Render::Light::Type::Ambient);
    build(257, perspective);
    EXPECT_TRUE(candidate(grid, 0, 128, 128, 1.f));
    build(257, identity);
    EXPECT_EQ(grid.header.words, 0u);
    build(16384, perspective);
    EXPECT_TRUE(grid.masks.empty());
    EXPECT_EQ(grid.header.words, 0u);
    lights.clear();
    build(257, perspective);
    EXPECT_EQ(grid.header.words, 0u);
}
} // namespace
