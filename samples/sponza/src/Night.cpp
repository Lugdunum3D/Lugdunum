#include "Application.hpp"

#include <cmath>
#include <initializer_list>
#include <string>
#include <vector>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/Material.hpp>
#include <lug/Graphics/Builder/Mesh.hpp>

namespace {

using namespace lug::Graphics;
using lug::Math::Vec3f;

struct Panels {
    std::vector<Vec3f> positions;
    std::vector<Vec3f> normals;

    void triangle(Vec3f a, Vec3f b, Vec3f c) {
        const auto normal = lug::Math::normalize(lug::Math::cross(Vec3f{b - a}, Vec3f{c - a}));
        positions.insert(positions.end(), {a, b, c});
        normals.insert(normals.end(), 3, normal);
    }

    void quad(Vec3f a, Vec3f b, Vec3f c, Vec3f d) {
        triangle(a, b, c);
        triangle(a, c, d);
    }

    void addTo(Builder::Mesh& mesh, Resource::SharedPtr<Render::Material> material) const {
        using Attribute = Render::Mesh::PrimitiveSet::Attribute::Type;
        auto* part = mesh.addPrimitiveSet();
        part->setMaterial(material);
        const auto count = static_cast<uint32_t>(positions.size());
        part->addAttributeBuffer(positions.data(), sizeof(Vec3f), count, Attribute::Position);
        part->addAttributeBuffer(normals.data(), sizeof(Vec3f), count, Attribute::Normal);
    }
};

// The local origin is the centre of the glowing glass, also the light position.
Resource::SharedPtr<Render::Mesh> lanternMesh(Renderer& renderer, bool hanging) {
    Panels brass, glass;
    for (int side = 0; side < 6; ++side) {
        const auto vertex = [](int i, float y, float radius) -> Vec3f {
            const float angle = (i % 6) * lug::Math::pi<float>() / 3.f;
            return {radius * std::cos(angle), y, radius * std::sin(angle)};
        };
        const auto band = [&](float y0, float r0, float y1, float r1) {
            brass.quad(vertex(side, y0, r0), vertex(side, y1, r1),
                       vertex(side + 1, y1, r1), vertex(side + 1, y0, r0));
        };
        brass.triangle({0.f, -0.15f, 0.f}, vertex(side, -0.15f, 0.115f), vertex(side + 1, -0.15f, 0.115f));
        band(-0.15f, 0.115f, -0.11f, 0.095f);
        const auto a = vertex(side, -0.11f, 0.095f);
        const auto b = vertex(side + 1, -0.11f, 0.095f);
        const Vec3f rib = a + (b - a) * 0.15f;
        const Vec3f up{0.f, 0.22f, 0.f};
        brass.quad(a, a + up, rib + up, rib);
        const Vec3f low{0.f, 0.045f, 0.f}, high{0.f, 0.058f, 0.f};
        glass.quad(rib, rib + low, b + low, b);
        brass.quad(rib + low, rib + high, b + high, b + low);
        glass.quad(rib + high, rib + up, b + up, b + high);
        band(0.11f, 0.095f, 0.13f, 0.13f);
        band(0.13f, 0.13f, 0.21f, 0.01f);
        if (hanging) {
            band(0.21f, 0.01f, 0.63f, 0.01f);
        } else {
            brass.triangle({0.f, 0.23f, 0.f}, vertex(side + 1, 0.21f, 0.01f), vertex(side, 0.21f, 0.01f));
        }
    }

    Builder::Material material{renderer};
    material.setBaseColorFactor({0.36f, 0.18f, 0.055f, 1.f});
    material.setMetallicFactor(0.75f);
    material.setRoughnessFactor(0.38f);
    auto frame = material.build();
    material.setMetallicFactor(0.f);
    material.setEmissiveFactor({2.1f, 0.71f, 0.12f});
    auto panes = material.build();
    if (!frame || !panes) {
        return nullptr;
    }
    Builder::Mesh mesh{renderer};
    brass.addTo(mesh, frame);
    glass.addTo(mesh, panes);
    return mesh.build();
}

} // namespace

bool Application::initLanterns() {
    auto& renderer = *_graphics.getRenderer();
    auto standing = lanternMesh(renderer, false);
    auto pendant = lanternMesh(renderer, true);
    if (!standing || !pendant) {
        return false;
    }

    // World-space mounts on the Khronos model. Keep the sources independent
    // of mesh visibility so a lantern outside the view can still light a wall.
    Builder::Light builder{renderer};
    builder.setConstantAttenuation(0.16f);
    builder.setLinearAttenuation(0.f);
    builder.setQuadraticAttenuation(1.f);
    int index = 0;
    const auto place = [&](const Resource::SharedPtr<Render::Mesh>& mesh, std::initializer_list<Vec3f> mounts,
                           Vec3f scale = Vec3f(1.f)) {
        for (const auto& position : mounts) {
            auto light = builder.build();
            if (!light) {
                return false;
            }
            auto* node = _scene->createSceneNode("lantern-" + std::to_string(++index));
            _scene->getRoot().attachChild(*node);
            node->setPosition(position);
            node->scale(scale);
            node->attachMeshInstance(mesh);
            node->setCastShadows(false);
            // The benchmark moves lights independently of the 20 visible meshes.
            if (_benchmark && _benchmark->isLights()) {
                node = _scene->createSceneNode("light-" + std::to_string(index));
                _benchmarkLights.push_back({node, position});
            }
            node->attachLight(light);
        }
        return true;
    };

    // Four existing braziers, then taller lanterns on the upper balustrades.
    builder.setType(Render::Light::Type::Point);
    builder.setDistance(5.9f);
    builder.setColor({1.75f, 0.54f, 0.11f, 1.f});
    for (float z : {-1.76f, 1.15f}) {
        if (!place(standing, {{-4.95f, 1.14f, z}, {3.90f, 1.14f, z}})) {
            return false;
        }
    }
    builder.setColor({1.20f, 0.42f, 0.102f, 1.f});
    for (float z : {-2.025f, 1.43f}) {
        if (!place(standing, {{-5.70f, 4.355f, z}, {-2.76f, 4.355f, z}, {1.67f, 4.355f, z}, {4.70f, 4.355f, z}},
                   {1.18f, 1.7f, 1.18f})) {
            return false;
        }
    }

    // Entrance and gallery centres. The pendants hang from the vault at y = 3.07.
    builder.setColor({1.3f, 0.50f, 0.15f, 1.f});
    if (!place(pendant, {{9.17f, 2.45f, -0.30f}, {-0.52f, 2.45f, -3.96f}, {-0.52f, 2.45f, 3.40f}})) {
        return false;
    }

    // Downlights at either end of each gallery and a tilted beam on the far lion.
    builder.setType(Render::Light::Type::Spot);
    builder.setDistance(5.5f);
    builder.setFalloffAngle(1.36f);
    builder.setFalloffExponent(4.f);
    builder.setDirection({0.f, -1.f, 0.f});
    builder.setColor({6.5f, 2.45f, 0.73f, 1.f});
    for (float z : {-3.96f, 3.40f}) {
        if (!place(pendant, {{-6.44f, 2.45f, z}, {5.40f, 2.45f, z}})) {
            return false;
        }
    }
    builder.setDirection({-0.85f, -1.f, 0.f});
    if (!place(pendant, {{-10.19f, 2.45f, -0.30f}})) {
        return false;
    }
    if (!_benchmark || !_benchmark->isLights()) {
        return true;
    }

    // Four sources in each of 9 bays x 5 lanes. Stride 17 visits all 45 cells
    // before repeating, so shorter prefixes span both levels of the building.
    builder.setDistance(3.2f);
    builder.setDirection({0.f, -1.f, 0.f});
    builder.setColor({0.36f, 0.14f, 0.045f, 1.f});
    for (unsigned i = 0; i < 180; ++i) {
        const auto cell = i * 17 % 45;
        const auto lane = cell / 9;
        const float x = -8.5f + 2.f * (cell % 9) + (i / 45 % 2 ? 0.40f : -0.40f);
        const float y = (lane >= 3 ? 4.85f : 1.55f) + (i >= 90 ? 0.65f : 0.f);
        const float z = lane == 2 ? -0.3f : (lane == 0 || lane == 3 ? -3.8f : 3.2f);
        builder.setType(i % 4 == 3 ? Render::Light::Type::Spot : Render::Light::Type::Point);
        auto light = builder.build();
        if (!light) {
            return false;
        }
        auto* node = _scene->createSceneNode("light-" + std::to_string(++index));
        node->attachLight(light);
        _benchmarkLights.push_back({node, {x, y, z}});
    }
    return true;
}

void Application::addLightCases(SampleBenchmark::Scenario scenario, Vec3f focus) {
    const auto setCamera = scenario.configure;
    scenario.shadow = ShadowBenchmark::blended(2048, 3);
    for (unsigned count : {0u, 1u, 4u, 20u, 50u, 100u, 200u}) {
        scenario.localLights = count;
        for (bool overlap : {false, true}) {
            scenario.mode = overlap ? "Overlapping" : "Distributed";
            scenario.configure = [this, setCamera, count, spots = scenario.spotLights(), overlap, focus]() {
                return setCamera() && configureLights(count, spots, overlap, focus);
            };
            _benchmark->add(scenario);
        }
    }
}

bool Application::configureLights(unsigned count, unsigned spots, bool overlap, Vec3f focus) {
    unsigned points = count - spots;
    // Detach inactive sources instead of sending zero-intensity lights to the shader.
    // Reattach in stable order even when the long run visits the cases in reverse.
    for (unsigned i = 0; i < _benchmarkLights.size(); ++i) {
        const auto& source = _benchmarkLights[i];
        auto* node = source.node;
        node->setParent(nullptr);
        auto& remaining = node->getLight()->getType() == Render::Light::Type::Spot ? spots : points;
        if (!remaining) {
            continue;
        }
        --remaining;
        Vec3f position = source.position;
        if (overlap) {
            // A compact 10 x 5 x 4 grid around a visible patch in each view.
            const auto cell = i * 37 % 200;
            position = focus + Vec3f{0.10f * (cell % 10) - 0.45f,
                                     0.10f * (cell / 10 % 5) - 0.20f,
                                     0.20f * (cell / 50) - 0.30f};
        }
        node->setPosition(position);
        _scene->getRoot().attachChild(*node);
    }
    return !points && !spots;
}
