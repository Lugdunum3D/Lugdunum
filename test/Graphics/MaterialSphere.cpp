#include <gtest/gtest.h>
#include "SphereMesh.hpp"
#include "SceneSettings.hpp"
#include "LightingReference.hpp"
#include "PbrColorReference.hpp"

#include <algorithm>
#include <cmath>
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

namespace scene = materials::scene;

TEST(MaterialsReference, ReproducesBothCameraPosesAndTheGrid) {
    EXPECT_EQ(scene::width, 1280);
    EXPECT_EQ(scene::height, 720);
    EXPECT_FALSE(scene::bloomEnabled);
    EXPECT_EQ(scene::gridSide, 7);
    EXPECT_FLOAT_EQ(scene::spacing, 2.5f);
    EXPECT_FLOAT_EQ(scene::fovY, 45.f);
    EXPECT_FLOAT_EQ(scene::nearPlane, 0.1f);
    using Iron = materials::RustedIron;
    EXPECT_EQ(scene::initialMaps, unsigned(Iron::BaseColor | Iron::MetallicRoughness | Iron::Normal));

    const float aspect = float(scene::width) / scene::height;
    const materials::Orbit start;
    EXPECT_EQ(scene::eye(false, start, aspect), (Vec3f{0.f, 0.f, 25.f}));
    EXPECT_EQ(scene::eye(true, start, aspect), (Vec3f{0.f, 0.f, 3.4f}));
}

TEST(MaterialsReference, OrbitMatchesFixedTimePoses) {
    const float aspect = float(scene::width) / scene::height;
    // Sample absolute times from the initial pose, avoiding accumulated frame deltas.
    for (int frame : {0, 30, 60, 90, 120}) {
        materials::Orbit orbit;
        orbit.advance(frame / 60.f);
        const auto position = scene::eye(true, orbit, aspect);
        const double yaw = (frame / 60.) * 20. * std::acos(-1.) / 180.;
        EXPECT_NEAR(position.x(), 3.4 * std::sin(yaw), 1e-6);
        EXPECT_NEAR(position.y(), 0., 1e-6);
        EXPECT_NEAR(position.z(), 3.4 * std::cos(yaw), 1e-6);
    }
}

TEST(MaterialsReference, FourLightsSupplyUnitRadianceAtTheOrigin) {
    const auto lights = scene::lightPositions();
    ASSERT_EQ(lights.size(), 4u);
    EXPECT_EQ(scene::lightColor(), (Vec4f{300.f, 300.f, 300.f, 1.f}));
    for (size_t i = 0; i < lights.size(); ++i) {
        EXPECT_EQ(lights[i], (Vec3f{i < 2 ? -10.f : 10.f, i % 2 ? 10.f : -10.f, 10.f}));
        EXPECT_FLOAT_EQ(scene::lightColor().x() / dot(lights[i], lights[i]), 1.f);
    }
}

TEST(MaterialsReference, KeepsClassicDefaultsAndTexturedAlias) {
    materials::Options defaults;
    const char* plain[]{"materials"};
    ASSERT_TRUE(defaults.parse(1, plain));
    EXPECT_EQ(defaults.subject, materials::Subject::Grid);
    EXPECT_FALSE(defaults.msaa);
    EXPECT_FALSE(defaults.rig.preset);

    const char* old[]{"materials", "--textured", "--msaa4x"};
    materials::Options textured;
    ASSERT_TRUE(textured.parse(3, old));
    EXPECT_EQ(textured.subject, materials::Subject::Iron);
    EXPECT_TRUE(textured.msaa);
    for (const auto* arg : {"--lighting=invalid", "--subject=invalid", "--textured", "--subject=blue", "--lighting=garage"}) {
        const char* bad[]{"materials", "--lighting=classic", "--subject=grid", arg};
        materials::Options invalid;
        EXPECT_FALSE(invalid.parse(4, bad));
    }
}

TEST(MaterialsReference, SelectsAllSubjectsAndPreservesViewRelativeLightDirection) {
    for (const auto& rig : materials::rigs) {
        const std::string light = std::string{"--lighting="} + rig.key;
        for (auto subject : materials::subjects) {
            const std::string item = std::string{"--subject="} + materials::key(subject);
            const char* args[]{"materials", item.c_str(), light.c_str()};
            materials::Options options;
            ASSERT_TRUE(options.parse(3, args));
            EXPECT_EQ(options.subject, subject);
            EXPECT_EQ(options.rig.preset, rig.preset);
        }
    }
    const auto& garage = materials::rigs[2];
    const auto& pex = materials::rigs[3];
    EXPECT_STREQ(garage.preset->environment, pex.preset->environment);
    EXPECT_EQ(garage.yaw, pex.yaw);
    EXPECT_FLOAT_EQ(garage.preset->directional, 0.f);
    EXPECT_FLOAT_EQ(pex.preset->directional, 1.f);
    const auto light = pex.world(pex.preset->direction);
    EXPECT_EQ(light, (Vec3f{1.f, -2.f, -2.f}));
    EXPECT_FLOAT_EQ(dot(light, pex.world({1.f, 0.f, 0.f})), -2.f);
    EXPECT_FLOAT_EQ(dot(light, pex.world({0.f, 0.f, 1.f})), -1.f);
}

TEST(MaterialsReference, SwitchesBetweenAllCameraFramesWithoutChangingLocalPosition) {
    const Vec3f point{1.125f, -3.f, 10.5f};
    for (const auto& from : materials::rigs) {
        for (const auto& to : materials::rigs) {
            const auto target = to.world(from.local(from.world(point)));
            EXPECT_EQ(target, to.world(point));
            EXPECT_EQ(to.local(target), point);
        }
    }
}

TEST(MaterialsReference, RestoresAllPresetContributionsAfterEditing) {
    for (const auto& rig : materials::rigs) {
        materials::LightingSettings state{rig};
        state.diffuse = state.specular = state.directional = false;
        state = materials::LightingSettings{state.rig};
        EXPECT_EQ(state.diffuse, rig.preset != nullptr);
        EXPECT_EQ(state.specular, rig.preset != nullptr);
        EXPECT_EQ(state.directional, rig.preset == &lighting::garageDirectional);
    }
}

TEST(MaterialsReference, UsesLinearCalibrationColorsAndIsolatesRoughness) {
    using materials::Subject;
    const auto& chrome = materials::calibration[static_cast<size_t>(Subject::Chrome)];
    const auto& satin = materials::calibration[static_cast<size_t>(Subject::Satin)];
    const auto& grey = materials::calibration[static_cast<size_t>(Subject::Grey)];
    const auto& blue = materials::calibration[static_cast<size_t>(Subject::Blue)];
    EXPECT_EQ(chrome.color, satin.color);
    EXPECT_FLOAT_EQ(chrome.metallic, 1.f);
    EXPECT_FLOAT_EQ(satin.metallic, 1.f);
    EXPECT_FLOAT_EQ(chrome.roughness, 0.f);
    EXPECT_FLOAT_EQ(satin.roughness, 0.3f);
    EXPECT_EQ(grey.color, (Vec4f{0.18f, 0.18f, 0.18f, 1.f}));
    EXPECT_EQ(blue.color, (Vec4f{0.1f, 0.5f, 0.8f, 1.f}));
    EXPECT_FLOAT_EQ(grey.metallic, 0.f);
    EXPECT_FLOAT_EQ(blue.metallic, 0.f);
    EXPECT_FLOAT_EQ(grey.roughness, 1.f);
    EXPECT_FLOAT_EQ(blue.roughness, 0.5f);
}

TEST(PbrLegacy, BothClearsExplainTheMaterialsBackground) {
    const auto clear = scene::clearColor();
    const double rgb[]{clear.x(), clear.y(), clear.z()};
    const int expected[]{46, 53, 65};
    for (size_t i = 0; i < 3; ++i) {
        const auto value = pbr::evaluateLegacyPipeline(rgb[i]);
        // The uncovered sky target is added to the post-processed scene.
        EXPECT_EQ(pbr::quantizeUnorm8(value.stored + value.encoded), expected[i]);
    }
}
} // namespace
