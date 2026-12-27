#include <gtest/gtest.h>
#include "SphereMesh.hpp"
#include "Orbit.hpp"

#include <algorithm>
#include <vector>

namespace {
using namespace lug::Math;

TEST(MaterialSphere, UnitNormalsAndOrthogonalTangents) {
    const materials::SphereMesh mesh;
    ASSERT_EQ(mesh.positions.size(), mesh.tangents.size());
    ASSERT_EQ(mesh.positions.size(), mesh.texCoords.size());
    for (size_t i = 0; i < mesh.positions.size(); ++i) {
        const auto& normal = mesh.positions[i];
        const auto& tangent = mesh.tangents[i];
        const Vec3f direction{tangent.x(), tangent.y(), tangent.z()};
        EXPECT_NEAR(normal.length(), 1.f, 1e-6f);
        EXPECT_NEAR(direction.length(), 1.f, 1e-6f);
        EXPECT_NEAR(dot(normal, direction), 0.f, 1e-6f);
        EXPECT_EQ(tangent.w(), 1.f);
    }
}

TEST(MaterialSphere, SeamSharesPositionAndTangentButSplitsU) {
    const materials::SphereMesh mesh;
    ASSERT_EQ(mesh.positions.size(), 63u * 65u + 2u * 64u);
    ASSERT_EQ(mesh.positions.size(), mesh.tangents.size());
    ASSERT_EQ(mesh.positions.size(), mesh.texCoords.size());
    for (size_t row = 0; row < 63; ++row) {
        const size_t start = row * 65;
        const size_t end = start + 64;
        EXPECT_EQ(mesh.positions[start], mesh.positions[end]);
        EXPECT_EQ(mesh.tangents[start], mesh.tangents[end]);
        EXPECT_EQ(mesh.texCoords[start].x(), 0.f);
        EXPECT_EQ(mesh.texCoords[end].x(), 1.f);
        EXPECT_EQ(mesh.texCoords[start].y(), mesh.texCoords[end].y());
    }
}

TEST(MaterialSphere, AllTrianglesFaceOutwardsIncludingBothCaps) {
    const materials::SphereMesh mesh;
    ASSERT_EQ(mesh.indices.size(), 8064u * 3);
    ASSERT_EQ(mesh.positions.size(), mesh.texCoords.size());
    std::vector<bool> used(mesh.positions.size());
    for (auto index : mesh.indices) {
        ASSERT_LT(index, mesh.positions.size());
        used[index] = true;
    }
    EXPECT_TRUE(std::all_of(used.begin(), used.end(), [](bool value) { return value; }));
    for (size_t i = 0; i < mesh.indices.size(); i += 3) {
        const auto a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
        const Vec3f ab = mesh.positions[b] - mesh.positions[a];
        const Vec3f ac = mesh.positions[c] - mesh.positions[a];
        ASSERT_GT(dot(cross(ab, ac), mesh.positions[a]), 0.f) << "Triangle " << i / 3;
        const auto range = std::minmax({mesh.texCoords[a].x(), mesh.texCoords[b].x(), mesh.texCoords[c].x()});
        ASSERT_LE(range.second - range.first, 1.f / 64.f);
    }
}

TEST(MaterialOrbit, RespectsRadiusAndStartsInFront) {
    materials::Orbit orbit;
    EXPECT_EQ(orbit.position(16.f / 9.f), (Vec3f{0.f, 0.f, orbit.distance}));
    for (float elevation : {-85.f, 0.f, 85.f}) {
        orbit.elevation = elevation;
        for (int angle = 0; angle < 360; angle += 15) {
            orbit.azimuth = static_cast<float>(angle);
            const auto eye = orbit.position(1.f);
            EXPECT_NEAR(eye.length(), orbit.distance, 1e-5f);
            EXPECT_NEAR(orbit.position(0.5f).length(), 2.f * orbit.distance, 1e-5f);
            EXPECT_GT(eye.x() * eye.x() + eye.z() * eye.z(), 0.f);
        }
    }
}

TEST(MaterialOrbit, AdvancesInDegreesPerSecondAndWraps) {
    materials::Orbit orbit;
    orbit.speed = 45.f;
    orbit.advance(2.f);
    EXPECT_NEAR(orbit.position(1.f).x(), orbit.distance, 1e-5f);
    orbit.advance(6.f);
    EXPECT_FLOAT_EQ(orbit.azimuth, 0.f);
    for (int i = 0; i < 60; ++i) {
        orbit.advance(1.f / 60.f);
    }
    EXPECT_NEAR(orbit.azimuth, 45.f, 1e-4f);
}
} // namespace
