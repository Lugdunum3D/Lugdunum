#include "../PbrLightingReference.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

#include <lug/Core/Application.hpp>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/Material.hpp>
#include <lug/Graphics/Builder/Mesh.hpp>
#include <lug/Graphics/Builder/Scene.hpp>
#include <lug/Graphics/Builder/SkyBox.hpp>
#include <lug/Graphics/Builder/Texture.hpp>
#include <lug/Graphics/Scene/Scene.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>

namespace {
namespace gfx = lug::Graphics;
namespace vk = gfx::Vulkan;
using Vec3 = lug::Math::Vec3f;
using Capture = vk::Render::ToneMappingCapture;
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

class ProbeApp final : public lug::Core::Application {
public:
    ProbeApp(bool tangents, bool msaa) : Application{{"Forward probes", {0, 1, 0}}} {
        auto& window = getRenderWindowInfo();
        window.allowReadback = true;
        window.windowInitInfo.width = tangents ? 1120 : 501;
        window.windowInitInfo.height = tangents ? 320 : 501;
        auto& renderer = getGraphicsInfo().rendererInitInfo;
        renderer.displayMode = tangents ? gfx::Renderer::DisplayMode::Normal : gfx::Renderer::DisplayMode::Full;
        renderer.antialiasing = msaa ? gfx::Renderer::Antialiasing::MSAA4X : gfx::Renderer::Antialiasing::NoAA;
        renderer.bloomEnabled = false;
    }
    void onEvent(const lug::Window::Event&) override {}
    void onFrame(const lug::System::Time&) override {}
};

void drawFrame(vk::Renderer& renderer, vk::Render::Window& window) {
    lug::Window::Event event;
    while (window.pollEvent(event)) {
        CHECK(event.type != lug::Window::Event::Type::Close);
    }
    CHECK(renderer.beginFrame(lug::System::Time{16667}) == gfx::FrameStatus::Ready);
    CHECK(renderer.endFrame() == gfx::FrameStatus::Ready);
}

Capture::Frame readFrame(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture) {
    drawFrame(renderer, window);
    CHECK(capture.request());
    Capture::Frame frame;
    for (int i = 0; !capture.tryTake(frame); ++i) {
        CHECK(i < 12);
        drawFrame(renderer, window);
    }
    return frame;
}

auto buildQuad(vk::Renderer& renderer, const std::array<Vec3, 4>& points, const std::array<Vec3, 4>& normals,
               const std::array<uint16_t, 6>& indices, const std::array<lug::Math::Vec2f, 4>* uv = nullptr,
               const lug::Math::Vec4f* tangent = nullptr, const std::array<lug::Math::Vec4f, 4>* colors = nullptr) {
    gfx::Builder::Mesh builder{renderer};
    auto* quad = builder.addPrimitiveSet();
    using Primitive = gfx::Render::Mesh::PrimitiveSet;
    using Attribute = Primitive::Attribute::Type;
    quad->setMode(Primitive::Mode::Triangles);
    const auto add = [quad](Attribute type, const auto& data) {
        quad->addAttributeBuffer(data.data(), sizeof(data[0]), static_cast<uint32_t>(data.size()), type);
    };
    add(Attribute::Indice, indices);
    add(Attribute::Position, points);
    add(Attribute::Normal, normals);
    if (uv) {
        add(Attribute::TexCoord, *uv);
    }
    if (colors) {
        add(Attribute::Color, *colors);
    }
    if (tangent) {
        const std::array<lug::Math::Vec4f, 4> directions{{*tangent, *tangent, *tangent, *tangent}};
        add(Attribute::Tangent, directions);
        return builder.build();
    }
    return builder.build();
}

void checkTangents(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture, gfx::Scene::Scene& scene) {
    // Nonzero, distinct X and Y reveal either axis being flipped or swapped.
    constexpr unsigned char pixel[]{204, 229, 230, 255};
    gfx::Builder::Texture texture{renderer};
    CHECK(texture.addLayer(1, 1, gfx::Render::Texture::Format::R8G8B8A8_UNORM, pixel));
    auto map = texture.build();
    CHECK(map);
    gfx::Builder::Material material{renderer};
    material.setNormalTexture(map);
    material.setDoubleSided(true);
    auto surface = material.build();
    CHECK(surface);

    // Four U/V orientations and a collapsed mapping, front and back.
    // Include a transformed tangent and both sides of the UV precision threshold.
    const std::array<Vec3, 4> points{{
        {-0.5f, -0.5f, -2.f}, {0.5f, -0.5f, -2.f}, {0.5f, 0.5f, -2.f}, {-0.5f, 0.5f, -2.f}
    }};
    constexpr int columns = 9;
    for (int i = 0; i < 2 * columns; ++i) {
        const int column = i % columns;
        const float u = (column & 1) ? -0.5f : 0.5f;
        const float v = (column & 2) ? -0.5f : 0.5f;
        const bool back = i >= columns;
        std::array<lug::Math::Vec2f, 4> uv{{{-u, v}, {u, v}, {u, -v}, {-u, -v}}};
        if (column == 4) {
            // V = U / 2 + 1 / 4. Interpolation can leave a nonzero determinant.
            for (auto& coord : uv) {
                const float t = coord.x() * 0.5f + coord.y() * 0.25f;
                coord = {t, t * 0.5f + 0.25f};
            }
        }
        if (column >= 6) {
            for (auto& coord : uv) {
                // Three cases: unresolved V, unresolved area despite varying U and V,
                // and a narrow but resolvable range of V around the same offset.
                if (column == 7) {
                    coord = {0.3f + coord.x(), 0.4f + 0.5f * coord.x() + 1e-6f * coord.y()};
                } else {
                    coord.y() = 0.3f + coord.y() * (column == 6 ? 1e-6f : 1e-4f);
                }
            }
        }
        std::array<Vec3, 4> normals;
        normals.fill({0.f, 0.f, back ? -1.f : 1.f});
        std::array<uint16_t, 6> indices{{0, 1, 2, 0, 2, 3}};
        if (back) {
            indices = {{0, 2, 1, 0, 3, 2}};
        }
        const lug::Math::Vec4f tangent{0.70710678f, 0.70710678f, 0.f, 1.f};
        auto mesh = buildQuad(renderer, points, normals, indices, &uv, column == 5 ? &tangent : nullptr);
        CHECK(mesh);
        auto* node = scene.createSceneNode("tile" + std::to_string(i));
        scene.getRoot().attachChild(*node);
        node->setPosition({static_cast<float>(column) - 4.f, back ? -0.5f : 0.5f, 0.f});
        if (column == 4) {
            node->scale({0.552f, 0.468f, 1.f});
        } else if (column == 5) {
            node->scale({0.8f, 0.4f, 1.f});
        }
        node->attachMeshInstance(mesh, surface);
    }

    const auto frame = readFrame(renderer, window, capture);
    // Read signed normals before tone mapping. Decode the actual UNORM texel.
    const Vec3 n = lug::Math::normalize(Vec3{2.f * pixel[0] - 255.f, 2.f * pixel[1] - 255.f, 2.f * pixel[2] - 255.f});
    for (unsigned i = 0; i < 2 * columns; ++i) {
        const unsigned column = i % columns;

        const float face = i >= columns ? -1.f : 1.f;
        Vec3 expected = (column == 4 || column == 6 || column == 7) ? Vec3{0.f, 0.f, 1.f} :
            Vec3{face * ((column & 1) ? -n.x() : n.x()), face * ((column & 2) ? -n.y() : n.y()), n.z()};
        if (column == 5) {
            // (1,1) becomes (2,1) up to scale. Flipping the face also flips N in N x T.
            expected = {(2.f * face * n.x() - n.y()) / std::sqrt(5.f),
                        (face * n.x() + 2.f * n.y()) / std::sqrt(5.f), n.z()};
        }
        // A single centre sample can miss a quantized derivative elsewhere on a patch.
        for (unsigned j = 0; j < 17; ++j) {
            const unsigned x = (2 * column + 1) * frame.before.width / (2 * columns);
            const unsigned y = (2 * (i / columns) + 1) * frame.before.height / 4;
            std::array<float, 4> actual{};
            CHECK(frame.before.rgba(x + j - 8, y + 8 - j, actual));
            const Vec3 measured{actual[0], actual[1], actual[2]};
            const Vec3 delta = measured - expected;
            if (!(delta.length() < 0.001f)) {
                std::cerr << "Tile " << i << " normal " << actual[0] << " " << actual[1] << " " << actual[2] << '\n';
                throw std::runtime_error("tangent frame mismatch");
            }
        }
    }
}

void checkLighting(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture, gfx::Scene::Scene& scene,
                   const char* skyPath) {
    const bool ibl = skyPath != nullptr;
    // Oblique incidence distinguishes Schlick at V.H from both N.V and a constant F0.
    const Vec3 l{0.96f, 0.f, -0.28f};
    if (!ibl) {
        gfx::Builder::Light light{renderer};
        light.setType(gfx::Render::Light::Type::Directional);
        light.setDirection({-l.x(), -l.y(), -l.z()});
        light.setColor({1.f, 1.f, 1.f, 1.f});
        auto lamp = light.build();
        CHECK(lamp);
        scene.getRoot().attachLight(lamp);
    }

    gfx::Resource::SharedPtr<gfx::Render::SkyBox> prefiltered;
    if (ibl) {
        gfx::Builder::SkyBox sky{renderer};
        sky.setEnvironnementFilename(skyPath);
        auto env = sky.build();
        CHECK(env);
        prefiltered = env->createPrefilteredMap(renderer);
        CHECK(prefiltered);
    }

    // One point per patch, exactly at the pixel centre on an odd grid.
    // The R/G/B channels probe F0 = 0, 0.04 and 1 for a metal.
    constexpr std::array<double, 3> color{{0., 0.04, 1.}};
    std::array<std::array<double, 3>, 9> expected{};
    for (unsigned i = 0; i < 9; ++i) {
        const float x = static_cast<float>(i % 3) - 1.f;
        const float y = 1.f - static_cast<float>(i / 3);
        const float nv = std::array<float, 3>{0.25f, 0.5f, 0.9f}[i % 3];
        const float r = std::array<float, 3>{0.1f, 0.5f, 0.9f}[i / 3];
        const Vec3 v = lug::Math::normalize(Vec3{-x, -y, 8.f});
        const Vec3 tangent = lug::Math::normalize(Vec3{v.z(), 0.f, -v.x()});
        const Vec3 n = v * nv + tangent * std::sqrt(1.f - nv * nv);
        const Vec3 h = lug::Math::normalize(Vec3{v + l});
        const float metal = (ibl || i / 3 != 1) ? 1.f : 0.f;
        const auto lut = ibl ? pbr::integrateBrdf(nv, r) : pbr::SplitSum{};
        for (size_t c = 0; c < color.size(); ++c) {
            expected[i][c] = ibl ? lut.specular(color[c]) :
                pbr::direct(nv, lug::Math::dot(n, l), lug::Math::dot(n, h), lug::Math::dot(v, h), r, color[c], metal);
        }

        const std::array<Vec3, 4> points{{
            {-0.45f, -0.45f, 0.f}, {0.45f, -0.45f, 0.f}, {0.45f, 0.45f, 0.f}, {-0.45f, 0.45f, 0.f}
        }};
        std::array<Vec3, 4> normals;
        normals.fill(n);
        const std::array<uint16_t, 6> indices{{0, 1, 2, 0, 2, 3}};
        auto mesh = buildQuad(renderer, points, normals, indices);
        gfx::Builder::Material material{renderer};
        material.setBaseColorFactor({0.f, 0.04f, 1.f, 1.f});
        material.setMetallicFactor(metal);
        material.setRoughnessFactor(r);
        auto surface = material.build();
        CHECK(mesh && surface);
        if (ibl) {
            surface->setPrefilteredMap(prefiltered);
        }
        auto* node = scene.createSceneNode("tile" + std::to_string(i));
        scene.getRoot().attachChild(*node);
        node->setPosition({x, y, -8.f});
        node->attachMeshInstance(mesh, surface);
    }

    const auto frame = readFrame(renderer, window, capture);
    // Projected patch centres must fall on pixel centres in both dimensions.
    CHECK(frame.before.width % 6 == 3 && frame.before.height % 6 == 3);
    // The constant RGBE sky (64,64,64,126) has linear radiance 64.5 / 1024 with stb_image.
    constexpr double skyRadiance = 64.5 / 1024.;
    bool ok = true;
    for (unsigned i = 0; i < expected.size(); ++i) {
        std::array<float, 4> pixel{};
        CHECK(frame.before.rgba((2 * (i % 3) + 1) * frame.before.width / 6,
                                (2 * (i / 3) + 1) * frame.before.height / 6, pixel));
        for (unsigned c = 0; c < 3; ++c) {
            const double value = pixel[c] / (ibl ? skyRadiance : 1.);
            const double error = std::abs(value - expected[i][c]);
            if (!(error < (ibl ? 0.005 : 0.0005))) {
                std::cerr << "Patch " << i << " channel " << c << " expected " << expected[i][c]
                          << " got " << value << '\n';
                ok = false;
            }
        }
    }
    CHECK(ok);

}

// Read the linear HDR input to tone mapping. Keep collecting independent
// failures so that a bad alpha or extra draw cannot hide a missing light.
bool checkPixel(const Capture::Frame& frame, const char* label, unsigned count, unsigned x,
                std::array<double, 3> expected, bool checkAlpha = true) {
    std::array<float, 4> pixel{};
    CHECK(frame.before.rgba(x, frame.before.height / 2, pixel));
    bool ok = !checkAlpha || pixel[3] == 1.f;
    for (unsigned c = 0; c < 3; ++c) {
        ok &= std::abs(pixel[c] - expected[c]) <= (frame.bloomEnabled ? 0.005 : 0.001);
    }
    std::cout << label << " [" << count << "] RGBA " << pixel[0] << ' ' << pixel[1] << ' '
              << pixel[2] << ' ' << pixel[3];
    if (!ok) {
        std::cout << " expected RGB " << expected[0] << ' ' << expected[1] << ' ' << expected[2]
                  << (checkAlpha ? " alpha 1" : "");
    }
    std::cout << '\n';
    return ok;
}

gfx::Scene::Node& addNode(gfx::Scene::Scene& scene, const std::string& name) {
    auto* node = scene.createSceneNode(name);
    CHECK(node);
    scene.getRoot().attachChild(*node);
    return *node;
}

void addPanel(vk::Renderer& renderer, gfx::Scene::Scene& scene, const char* name, float x, float z,
              float halfSize, gfx::Resource::SharedPtr<gfx::Render::Material> material) {
    const std::array<Vec3, 4> corners{{
        {-halfSize, -halfSize, 0.f}, {halfSize, -halfSize, 0.f},
        {halfSize, halfSize, 0.f}, {-halfSize, halfSize, 0.f}
    }};
    std::array<Vec3, 4> normals;
    normals.fill(Vec3{0.f, 0.f, 1.f});
    auto mesh = buildQuad(renderer, corners, normals, {{0, 1, 2, 0, 2, 3}});
    CHECK(mesh && material);
    auto& node = addNode(scene, name);
    node.setPosition({x, 0.f, z});
    node.attachMeshInstance(mesh, material);
}

void checkAlphaToCoverage(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture,
                          gfx::Scene::Scene& scene, bool msaa) {
    // The alpha ramp crosses 0.25 at the centre of pixel 250 after the material factor.
    const std::array<Vec3, 4> points{{{-1.f, -1.f, 0.f}, {1.f, -1.f, 0.f}, {1.f, 1.f, 0.f}, {-1.f, 1.f, 0.f}}};
    const std::array<lug::Math::Vec4f, 4> colors{{
        {1.f, 1.f, 1.f, 0.f}, {1.f, 1.f, 1.f, 1.f}, {1.f, 1.f, 1.f, 1.f}, {1.f, 1.f, 1.f, 0.f}
    }};
    std::array<Vec3, 4> normals;
    normals.fill(Vec3{0.f, 0.f, 1.f});
    auto mesh = buildQuad(renderer, points, normals, {{0, 1, 2, 0, 2, 3}}, nullptr, nullptr, &colors);
    CHECK(mesh);

    // Same geometry, different coverage state. Zero cutoff must ignore the red panel's zero alpha.
    gfx::Builder::Material builder{renderer};
    const auto panel = [&](const char* name, float depth, float alpha, float cutoff, Vec3 emission) {
        builder.setBaseColorFactor({0.f, 0.f, 0.f, alpha});
        builder.setAlphaCutoff(cutoff);
        builder.setEmissiveFactor(emission);
        auto material = builder.build();
        CHECK(material);
        auto& node = addNode(scene, name);
        node.setPosition({0.f, 0.f, depth});
        node.attachMeshInstance(mesh, material);
    };
    panel("ramp", -2.f, 0.5f, 0.25f, {0.f, 1.f, 0.f});
    panel("opaque", -3.f, 0.f, 0.f, {1.f, 0.f, 0.f});
    builder.setBaseColorFactor({0.f, 0.f, 0.f, 0.75f});
    builder.setAlphaCutoff(0.75f);
    builder.setEmissiveFactor({0.f, 0.f, 1.f});
    addPanel(renderer, scene, "flat at cutoff", 1.25f, -2.f, 0.15f, builder.build());

    CHECK(!renderer.isAlphaToCoverageEnabled());
    const auto off = readFrame(renderer, window, capture);
    renderer.setAlphaToCoverageEnabled(true);
    const auto on = readFrame(renderer, window, capture);
    renderer.setAlphaToCoverageEnabled(false);
    const auto restored = readFrame(renderer, window, capture);
    CHECK(off.before.bytes == restored.before.bytes && off.after.bytes == restored.after.bytes);
    CHECK(checkPixel(on, "Below cutoff", 0, 246, {1., 0., 0.}));
    CHECK(checkPixel(on, "Above cutoff", 0, 254, {0., 1., 0.}));
    CHECK(checkPixel(on, "Flat at cutoff", 0, 459, {0., 0., 1.}));
    if (!msaa) {
        CHECK(off.before.bytes == on.before.bytes && off.after.bytes == on.after.bytes);
        return;
    }
    // The driver chooses the sample pattern. Check partial coverage without prescribing the mask.
    bool partial = false;
    for (unsigned y = 200; y < 240; ++y) {
        std::array<float, 4> pixel{};
        CHECK(on.before.rgba(250, y, pixel));
        CHECK(std::abs(pixel[0] + pixel[1] - 1.f) < 0.001f);
        partial |= pixel[1] > 0.f && pixel[1] < 1.f;
    }
    CHECK(partial);
}

auto makeWhite(vk::Renderer& renderer) {
    gfx::Builder::Material white{renderer};
    white.setBaseColorFactor({1.f, 1.f, 1.f, 1.f});
    white.setMetallicFactor(0.f);
    white.setRoughnessFactor(0.5f);
    return white.build();
}

using Light = gfx::Render::Light;

void checkAccumulation(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture,
                       gfx::Scene::Scene& scene, const char* skyPath, bool msaa) {
    // A non-black clear distinguishes the unlit occluder from missing geometry.
    window.getRenderViews().front()->setClearColor({0.125f, 0.f, 0.25f});
    gfx::Builder::Material black{renderer};
    black.setBaseColorFactor({0.f, 0.f, 0.f, 1.f});
    addPanel(renderer, scene, "occluder", -1.2f, -7.f, 0.2f, black.build());
    black.setEmissiveFactor({0.25f, 0.5f, 1.f});
    addPanel(renderer, scene, "emitter", -1.f, -8.f, 0.45f, black.build());
    black.setAlphaCutoff(0.5f);
    black.setBaseColorFactor({0.f, 0.f, 0.f, 0.f});
    black.setEmissiveFactor({1.f, 0.f, 0.f});
    addPanel(renderer, scene, "cutout", -0.75f, -6.f, 0.1f, black.build());

    gfx::Builder::SkyBox sky{renderer};
    sky.setEnvironnementFilename(skyPath);
    auto env = sky.build();
    CHECK(env);
    auto map = env->createPrefilteredMap(renderer);
    gfx::Builder::Material metal{renderer};
    metal.setBaseColorFactor({1.f, 1.f, 1.f, 1.f});
    metal.setMetallicFactor(1.f);
    metal.setRoughnessFactor(0.5f);
    auto mirror = metal.build();
    CHECK(map && mirror);
    mirror->setPrefilteredMap(map);
    addPanel(renderer, scene, "mirror", 0.f, -8.f, 0.45f, mirror);
    const double ibl = (64.5 / 1024.) * pbr::integrateBrdf(1., 0.5).specular(1.);

    gfx::Builder::Light builder{renderer};
    builder.setType(Light::Type::Ambient);
    builder.setColor({0.f, 0.f, 0.f, 1.f});
    auto lamp = builder.build();
    CHECK(lamp);
    bool ok = true;
    unsigned previous = 0;
    for (unsigned count : {0u, 1u, 49u, 50u, 51u, 100u, 101u, 128u, 129u, 256u}) {
        for (; previous < count; ++previous) {
            addNode(scene, "black" + std::to_string(previous)).attachLight(lamp);
        }
        const auto frame = readFrame(renderer, window, capture);
        CHECK(!frame.bloomEnabled && frame.before.width == 501);
        const auto& stats = renderer.getRenderStats().frame;
        std::cout << "Geometry [" << count << "] draws " << stats.sceneDrawCalls
                  << " triangles " << stats.triangles << '\n';
        ok &= stats.sceneDrawCalls == 4 && stats.triangles == 8;
        ok &= checkPixel(frame, "Occluder", count, 42, {0., 0., 0.});
        ok &= checkPixel(frame, "Emission", count, 96, {0.25, 0.5, 1.});
        ok &= checkPixel(frame, "Cutout", count, 125, {0.25, 0.5, 1.});
        ok &= checkPixel(frame, "IBL", count, 250, {ibl, ibl, ibl});
        // The edge x = -1 bisects pixel 83, covering two of its four samples.
        if (msaa && renderer.getPhysicalDeviceInfo()->properties.limits.standardSampleLocations) {
            ok &= checkPixel(frame, "Edge", count, 83, {0.125, 0.25, 0.5});
        }
    }
    renderer.setDisplayMode(gfx::Renderer::DisplayMode::Emissive);
    const auto debug = readFrame(renderer, window, capture);
    ok &= checkPixel(debug, "Emissive debug", previous, 96, {0.25, 0.5, 1.});
    ok &= checkPixel(debug, "Mirror debug", previous, 250, {0., 0., 0.});
    CHECK(ok);
}

void checkLightBloom(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture, gfx::Scene::Scene& scene) {
    addPanel(renderer, scene, "receiver", 0.f, -8.f, 0.9f, makeWhite(renderer));
    gfx::Builder::Light builder{renderer};
    builder.setType(Light::Type::Ambient);
    auto lamp = builder.build();
    CHECK(lamp && renderer.getBlurThreshold() == 0.5f);
    unsigned previous = 0;
    bool ok = true;
    for (unsigned count : {1u, 49u, 50u, 51u, 100u, 101u}) {
        for (; previous < count; ++previous) {
            addNode(scene, "ambient" + std::to_string(previous)).attachLight(lamp);
        }
        // Each half of a 100-light list is below threshold, the sum is above it.
        constexpr float energy = 100.f / 128.f;
        const float power = energy / count;
        lamp->setColor({power, power, power, 1.f});
        for (bool bloom : {false, true}) {
            renderer.isBloomEnabled(bloom);
            const auto frame = readFrame(renderer, window, capture);
            CHECK(frame.bloomEnabled == bloom);
            const double value = bloom ? 3. * energy : energy;
            ok &= checkPixel(frame, bloom ? "Bloom" : "Ambient", count, frame.before.width / 2,
                             {value, value, value}, false);
        }
    }
    CHECK(ok);
}

void checkLightSources(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture, gfx::Scene::Scene& scene) {
    addPanel(renderer, scene, "receiver", 0.f, -8.f, 0.45f, makeWhite(renderer));
    gfx::Builder::Light builder{renderer};
    builder.setType(Light::Type::Point);
    builder.setConstantAttenuation(1.f);
    builder.setLinearAttenuation(0.f);
    builder.setQuadraticAttenuation(0.f);
    auto dark = builder.build();
    builder.setColor({1.f, 0.f, 0.f, 1.f});
    auto red = builder.build();
    CHECK(dark && red);
    const double direct = pbr::direct(1., 1., 1., 1., 0.5, 1., 0.);
    bool ok = true;

    // Distinct positions keep even the inactive records distinguishable. Only
    // the indexed emitter can produce red. Check RGB independently of blending.
    std::array<gfx::Scene::Node*, 1025> points{};
    for (unsigned i = 0; i < points.size(); ++i) {
        points[i] = &addNode(scene, "point" + std::to_string(i));
        points[i]->setPosition({0.f, 0.f, -1.f - i / 256.f});
    }
    const auto sample = [&](const char* label, unsigned index, std::array<double, 3> color) {
        const auto frame = readFrame(renderer, window, capture);
        ok &= checkPixel(frame, label, index, frame.before.width / 2, color, false);
    };
    for (unsigned count : {129u, 256u}) {
        for (unsigned i = 0; i < count; ++i) points[i]->attachLight(dark);
        for (unsigned index : {0u, 49u, 50u, 127u, 128u, 255u}) {
            if (index >= count) continue;
            points[index]->attachLight(red);
            sample(count == 129 ? "Point/129" : "Point/256", index, {direct, 0., 0.});
            points[index]->attachLight(dark);
        }
        for (auto* node : points) node->attachLight(nullptr);
        sample("Empty", count, {0., 0., 0.});
    }

    // Cross 64 KiB with both the former 80-byte stride and the actual
    // SSBO layout (16-byte header, 64-byte records).
    // The last point is two units from the receiver, with attenuation 1 + 2 + 4.
    red->setLinearAttenuation(1.f);
    red->setQuadraticAttenuation(1.f);
    for (unsigned count : {819u, 820u, 1023u, 1024u, 1025u}) {
        for (unsigned i = 0; i + 1 < count; ++i) points[i]->attachLight(dark);
        points[count - 1]->setPosition({0.f, 0.f, -6.f});
        points[count - 1]->attachLight(red);
        sample("Attenuated tail", count, {direct / 7., 0., 0.});
    }
    for (auto* node : points) node->attachLight(nullptr);
    red->setLinearAttenuation(0.f);
    red->setQuadraticAttenuation(0.f);

    // A red point, a green point and a blue spot straddle two old batch boundaries.
    for (unsigned i = 0; i < 129; ++i) points[i]->attachLight(dark);
    points[49]->attachLight(red);
    builder.setColor({0.f, 0.5f, 0.f, 1.f});
    auto green = builder.build();
    builder.setType(Light::Type::Spot);
    builder.setColor({0.f, 0.f, 0.25f, 1.f});
    builder.setDirection({0.f, 0.f, -1.f});
    builder.setFalloffAngle(0.5f);
    builder.setFalloffExponent(2.f);
    auto spot = builder.build();
    CHECK(green && spot);
    points[50]->attachLight(green);
    points[128]->attachLight(spot);
    sample("Point + point + spot", 129, {direct, direct / 2., direct / 4.});
    spot->setDirection({1.f, 0.f, 0.f});
    sample("Outside cone", 129, {direct, direct / 2., 0.});
    points[49]->attachLight(dark);
    points[50]->attachLight(dark);
    points[128]->attachLight(dark);

    // From the sun, the blocker projects onto the centre of the receiver.
    // From the camera, they are disjoint. Depth-only mode must restore the light.
    addPanel(renderer, scene, "blocker", -0.75f, -7.f, 0.22f, makeWhite(renderer));
    gfx::Render::DirectionalShadowSettings shadows;
    shadows.enabled = true;
    shadows.resolution = 256;
    shadows.cascadeCount = 3;
    builder.setType(Light::Type::Directional);
    builder.setColor({1.f, 1.f, 1.f, 1.f});
    builder.setDirection({0.6f, 0.f, -0.8f});
    auto sun = builder.build();
    CHECK(sun);
    const double h = std::sqrt(0.9);
    const double lit = pbr::direct(1., 0.8, h, h, 0.5, 1., 0.);
    for (unsigned index : {0u, 49u, 50u, 100u, 128u}) {
        points[index]->attachLight(sun);
        for (bool enabled : {false, true}) {
            shadows.samplingEnabled = enabled;
            sun->setDirectionalShadowSettings(shadows);
            const double value = enabled ? 0. : lit;
            sample(enabled ? "Shadowed" : "Depth only", index, {value, value, value});
            const auto& stats = renderer.getRenderStats().frame;
            CHECK(stats.shadowDrawCalls > 0 && stats.shadowLayers == shadows.cascadeCount);
        }
        points[index]->attachLight(dark);
    }
    // Two directional lights share the same old batch-local index. Removing
    // an earlier point moves the sun from 50 to 49 without changing its shadow.
    builder.setColor({0.f, 1.f, 0.f, 1.f});
    builder.setDirection({0.f, 0.f, -1.f});
    auto fill = builder.build();
    CHECK(fill);
    points[50]->attachLight(sun);
    points[100]->attachLight(fill);
    sample("Sun + fill", 50, {0., direct, 0.});
    red->setDistance(1.f);
    points[0]->setPosition({5.f, 0.f, -7.f});
    points[0]->attachLight(red);
    sample("Sun after culling", 49, {0., direct, 0.});
    CHECK(renderer.getRenderStats().frame.culling.culledLights == 1);
    points[0]->attachLight(nullptr);
    sample("Sun + fill", 49, {0., direct, 0.});
    CHECK(ok);
}

void checkLightGrid(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture, gfx::Scene::Scene& scene,
                    vk::Render::View& view, gfx::Builder::Camera& camera) {
    addPanel(renderer, scene, "receiver", 0.f, -4.f, 4.f, makeWhite(renderer));
    gfx::Builder::Light builder{renderer};
    builder.setConstantAttenuation(1.f);
    builder.setType(Light::Type::Point);
    builder.setColor({1.f, 0.f, 0.f, 1.f});
    builder.setDistance(0.55f);
    auto point = builder.build();
    builder.setType(Light::Type::Spot);
    builder.setColor({0.f, 1.f, 0.f, 1.f});
    builder.setDirection({0.f, 0.f, -1.f});
    builder.setFalloffAngle(1.f);
    builder.setFalloffExponent(1.f);
    auto spot = builder.build();
    CHECK(point && spot);

    // The unlit records lie inside the camera, well in front of the receiver.
    // Move one across word boundaries and verify its footprint independently.
    std::array<gfx::Scene::Node*, 202> nodes{};
    for (unsigned i = 0; i < nodes.size(); ++i) {
        auto& node = addNode(scene, "lamp" + std::to_string(i));
        node.setPosition({0.f, 0.f, -1.f});
        node.attachLight(point);
        nodes[i] = &node;
    }
    const auto dark = readFrame(renderer, window, capture);

    // Grow the list while masks are disabled. Re-enabling them on the smaller
    // list must not force the two capacities to alternate on every frame.
    std::array<gfx::Scene::Node*, 128> extra{};
    for (unsigned i = 0; i < extra.size(); ++i) {
        extra[i] = &addNode(scene, "extra" + std::to_string(i));
        extra[i]->setPosition({0.f, 0.f, -1.f});
    }
    const auto cycle = [&]() {
        for (bool enabled : {false, true}) {
            view.setForwardPlusEnabled(enabled);
            for (auto* node : extra) node->attachLight(enabled ? nullptr : point);
            for (size_t i = 0; i < window.getSwapchain().getImages().size() + 1; ++i) {
                drawFrame(renderer, window);
            }
            CHECK(renderer.getRenderStats().frame.forwardPlusViews == (enabled ? 1u : 0u));
        }
    };
    cycle();
    cycle();
    const auto allocations = vk::API::DeviceMemory::getStats().allocations;
    cycle();
    CHECK(vk::API::DeviceMemory::getStats().allocations == allocations);

    const auto compare = [&](vk::Render::View& target, Capture& output, uint32_t expectedViews) {
        target.setForwardPlusEnabled(false);
        const auto full = readFrame(renderer, window, output);
        CHECK(renderer.getRenderStats().frame.forwardPlusViews == expectedViews - 1);
        target.setForwardPlusEnabled(true);
        const auto tiled = readFrame(renderer, window, output);
        CHECK(renderer.getRenderStats().frame.forwardPlusViews == expectedViews);
        CHECK(tiled.before.bytes == full.before.bytes && tiled.after.bytes == full.after.bytes);
        return tiled;
    };
    for (unsigned i : {0u, 31u, 32u, 33u, 63u, 64u, 65u, 199u, 201u}) {
        nodes[i]->setPosition({i % 2 ? 2.f : -2.f, i % 3 ? 2.f : -2.f, -3.75f});
        nodes[i]->attachLight(i % 2 ? spot : point);
        CHECK(compare(view, capture, 1).before.bytes != dark.before.bytes);
        nodes[i]->setPosition({0.f, 0.f, -1.f});
    }
    // No tile can reject a light when all spheres enclose the camera.
    point->setDistance(10.f);
    spot->setDistance(10.f);
    const auto dense = readFrame(renderer, window, capture);
    CHECK(renderer.getRenderStats().frame.forwardPlusViews == 0);
    CHECK(dense.before.bytes != dark.before.bytes);
    point->setDistance(0.55f);
    spot->setDistance(0.55f);
    for (auto* node : nodes) node->setPosition({-1.4f, 1.f, -3.75f});
    CHECK(compare(view, capture, 1).before.bytes != dark.before.bytes);

    auto info = view.getInfo();
    info.camera = camera.build();
    CHECK(info.camera);
    auto& secondCamera = addNode(scene, "second camera");
    secondCamera.attachCamera(info.camera);
    secondCamera.setPosition({-1.f, 0.5f, 0.f});
    auto* second = static_cast<vk::Render::View*>(window.createView(info));
    CHECK(second);
    auto* sub = second->getRenderTechnique()->getToneMappingCapture();
    CHECK(sub && sub->isSupported());
    CHECK(compare(*second, *sub, 2).before.bytes != dark.before.bytes);
}

void checkLightRange(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture, gfx::Scene::Scene& scene,
                     vk::Render::View& view, gfx::Builder::Camera& camera) {
    // Orthographic x in [-1.5, 1.5]. Both local centres lie outside the view.
    // The centre of the panel is sqrt(5) from each lamp, the eye is sqrt(53) away.
    addPanel(renderer, scene, "receiver", 0.f, -8.f, 1.4f, makeWhite(renderer));
    gfx::Builder::Light builder{renderer};
    builder.setConstantAttenuation(1.f);
    builder.setLinearAttenuation(0.f);
    builder.setQuadraticAttenuation(0.f);
    const auto add = [&](const char* name, Light::Type type, Vec3 position, const lug::Math::Vec4f& color,
                         float radius = 2.5f) {
        builder.setType(type);
        builder.setColor(color);
        auto light = builder.build();
        CHECK(light);
        light->setDistance(radius);
        auto& node = addNode(scene, name);
        node.setPosition(position);
        node.attachLight(light);
    };
    add("point", Light::Type::Point, {2.f, 0, -7}, {1, 0, 0, 1});
    builder.setDirection(lug::Math::normalize(Vec3{2, 0, -1}));
    builder.setFalloffAngle(0.5f);
    builder.setFalloffExponent(2.f);
    add("spot", Light::Type::Spot, {-2.f, 0, -7}, {0, 1, 0, 1});
    builder.setDirection({0, 0, -1});
    add("sun", Light::Type::Directional, {30.f, 0, -7}, {0, 0, 1, 1});
    add("ambient", Light::Type::Ambient, {-30.f, 0, -7}, {0, 0, 0.125f, 1});

    const double nl = 1. / std::sqrt(5.);
    const double nh = std::sqrt((1. + nl) / 2.);
    const double local = pbr::direct(1., nl, nh, nh, 0.5, 1., 0.);
    const double global = 0.125 + pbr::direct(1., 1., 1., 1., 0.5, 1., 0.);
    // A point behind the camera reaches the small near panel on the right.
    addPanel(renderer, scene, "near", 1.2f, -0.35f, 0.15f, makeWhite(renderer));
    add("behind", Light::Type::Point, {2, 0, 0.2f}, {1, 0, 0, 1}, 1.1f);

    // Keep shader range, attenuation and cone tests identical in the exhaustive path.
    auto& eye = *view.getCamera()->getParent();
    for (float x : {-2.25f, -2.f, -1.99f, -1.76f, 0.f, 1.76f, 1.99f, 2.f, 2.25f}) {
        eye.setPosition({x, 0, 0});
        view.setFrustumCullingEnabled(false);
        const auto all = readFrame(renderer, window, capture);
        CHECK(renderer.getRenderStats().frame.culling.culledLights == 0);
        view.setFrustumCullingEnabled(true);
        const auto frame = readFrame(renderer, window, capture);
        const auto& stats = renderer.getRenderStats().frame.culling;
        // The local spheres are tangent at x = -2 and +2. The near light drops out at x < -0.6.
        const unsigned rejected = (std::abs(x) > 2.f) + (x < -0.6f);
        std::cout << "Light visibility x=" << x << " culled=" << stats.culledLights
                  << "/" << stats.candidateLights << " HDR bytes=" << frame.before.bytes.size() << '\n';
        CHECK(stats.candidateLights == 5 && stats.culledLights == rejected);
        CHECK(!all.before.bytes.empty() && all.before.bytes == frame.before.bytes);
        if (std::abs(x) == 1.76f) {
            // At z = -8 the cutoff is sqrt(2.5^2 - 1) from the lamp axis.
            // Only the outer five columns receive red (right) or green (left).
            const unsigned channel = x < 0.f ? 0u : 1u;
            const auto edge = [&](unsigned inset) {
                std::array<float, 4> pixel{};
                const unsigned column = x < 0.f ? frame.before.width - 1 - inset : inset;
                CHECK(frame.before.rgba(column, frame.before.height / 2, pixel));
                return pixel[channel];
            };
            const float lit = edge(2), dark = edge(8);
            std::cout << "Range edge x=" << x << " lit=" << lit << " dark=" << dark << '\n';
            CHECK(lit > 0.01f && dark == 0.f);
        }
        if (x == 0.f) {
            CHECK(checkPixel(frame, "Range", 5, frame.before.width / 2, {local, local, global}));
            std::array<float, 4> pixel{};
            CHECK(frame.before.rgba(frame.before.width * 9 / 10, frame.before.height / 2, pixel));
            CHECK(pixel[0] > 0.01f);
        }
    }

    // Both panels intersect the frozen volume. All lights must follow the live eye.
    view.setFrustumFrozen(true);
    CHECK(view.isFrustumFrozen());
    eye.setPosition({0, 0, 0});
    const auto frozen = readFrame(renderer, window, capture);
    CHECK(renderer.getRenderStats().frame.culling.culledLights == 0);
    CHECK(checkPixel(frozen, "Frozen", 5, frozen.before.width / 2, {local, local, global}));
    view.setFrustumFrozen(false);

    // Same scene, different cameras and different sets of rejected lights.
    auto info = view.getInfo();
    info.camera = camera.build();
    CHECK(info.camera);
    auto& other = addNode(scene, "other camera");
    other.attachCamera(info.camera);
    other.setPosition({-2.25f, 0, 0});
    eye.setPosition({2.25f, 0, 0});
    auto* second = static_cast<vk::Render::View*>(window.createView(info));
    CHECK(second);
    auto* right = second->getRenderTechnique()->getToneMappingCapture();
    CHECK(right && right->isSupported());
    view.setFrustumCullingEnabled(false);
    second->setFrustumCullingEnabled(false);
    const auto allA = readFrame(renderer, window, capture);
    const auto allB = readFrame(renderer, window, *right);
    CHECK(allA.before.bytes != allB.before.bytes);
    view.setFrustumCullingEnabled(true);
    second->setFrustumCullingEnabled(true);
    CHECK(readFrame(renderer, window, capture).before.bytes == allA.before.bytes);
    CHECK(readFrame(renderer, window, *right).before.bytes == allB.before.bytes);
    const auto& totals = renderer.getRenderStats().frame.culling;
    CHECK(totals.candidateLights == 10 && totals.culledLights == 3);
}

void checkLightViews(vk::Renderer& renderer, vk::Render::Window& window, vk::Render::View& first,
                     gfx::Scene::Scene& scene, gfx::Builder::Camera& camera) {
    auto other = gfx::Builder::Scene{renderer}.build();
    auto info = first.getInfo();
    info.camera = camera.build();
    CHECK(info.camera && other);
    other->getRoot().attachCamera(info.camera);
    auto* second = static_cast<vk::Render::View*>(window.createView(info));
    CHECK(second);
    auto* a = first.getRenderTechnique()->getToneMappingCapture();
    auto* b = second->getRenderTechnique()->getToneMappingCapture();
    CHECK(a && b && a != b && b->isSupported());
    auto white = makeWhite(renderer);
    addPanel(renderer, scene, "left", 0.f, -8.f, 0.45f, white);
    addPanel(renderer, *other, "right", 0.f, -8.f, 0.45f, white);
    gfx::Builder::Light builder{renderer};
    builder.setType(Light::Type::Ambient);
    auto red = builder.build();
    auto blue = builder.build();
    CHECK(red && blue);
    scene.getRoot().attachLight(red);
    // Only the second view grows, empties and refills its light list.
    auto dark = builder.build();
    CHECK(dark);
    std::array<gfx::Scene::Node*, 128> extras{};
    for (unsigned i = 0; i < extras.size(); ++i) extras[i] = &addNode(*other, "extra" + std::to_string(i));
    bool ok = true;
    unsigned i = 0;
    for (unsigned count : {1u, 51u, 0u, 129u, 0u, 1u}) {
        ++i;
        other->getRoot().attachLight(count ? blue : nullptr);
        for (unsigned j = 0; j < extras.size(); ++j) extras[j]->attachLight(j + 1 < count ? dark : nullptr);
        const float value = i / 8.f;
        red->setColor({value, 0.f, 0.f, 1.f});
        blue->setColor({0.f, 0.f, 1.f - value, 1.f});
        CHECK(a->request() && b->request());
        Capture::Frame left, right;
        bool gotLeft = false, gotRight = false;
        for (unsigned n = 0; !gotLeft || !gotRight; ++n) {
            CHECK(n < 12);
            drawFrame(renderer, window);
            if (!gotLeft) gotLeft = a->tryTake(left);
            if (!gotRight) gotRight = b->tryTake(right);
        }
        CHECK(left.frameNumber == right.frameNumber);
        ok &= checkPixel(left, "First view", i, left.before.width / 2, {value, 0., 0.});
        ok &= checkPixel(right, "Second view", i, right.before.width / 2, {0., 0., count ? 1. - value : 0.});
    }
    CHECK(ok);
}

int run(int argc, char** argv) {
    const bool msaa = argc > 1 && std::string(argv[argc - 1]) == "--msaa";
    const int args = argc - (msaa ? 1 : 0);
    const bool tangents = args == 1;
    const std::string mode = tangents ? "" : argv[1];
    CHECK(tangents || (args == 3 && (mode == "--ibl" || mode == "--light-accumulation")) ||
          (args == 2 && (mode == "--direct" || mode == "--light-bloom" ||
                         mode == "--light-sources" || mode == "--light-views" || mode == "--light-range" || mode == "--light-grid" || mode == "--alpha-to-coverage")));
    ProbeApp app{tangents, msaa};
    CHECK(app.init(argc, argv));
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = static_cast<vk::Render::Window&>(*app.getWindow());
    auto& view = static_cast<vk::Render::View&>(*window.getRenderViews().front());
    auto* capture = view.getRenderTechnique()->getToneMappingCapture();
    CHECK(capture);
    if (!capture->isSupported()) {
        std::cout << "SKIP surface readback unavailable\n";
        return 77;
    }
    auto scene = gfx::Builder::Scene{renderer}.build();
    CHECK(scene);
    gfx::Builder::Camera camera{renderer};
    if (mode == "--light-grid") {
        camera.setFovY(90.f);
    } else {
        camera.setType(gfx::Builder::Camera::Type::Orthographic);
    }
    camera.setXMag(tangents ? 9.f : 3.f);
    camera.setYMag(tangents ? 2.f : 3.f);
    camera.setZNear(0.1f);
    camera.setZFar(10.f);
    auto eye = camera.build();
    CHECK(eye);
    auto& cameraNode = mode == "--light-range" ? addNode(*scene, "camera") : scene->getRoot();
    cameraNode.attachCamera(eye);
    view.attachCamera(eye);
    using AA = gfx::Renderer::Antialiasing;
    CHECK(renderer.getAntialiasing() == (msaa ? AA::MSAA4X : AA::NoAA));
    std::cout << "Forward MSAA=" << (msaa ? 4 : 1) << " on "
              << renderer.getPhysicalDeviceInfo()->properties.deviceName << '\n';
    if (mode == "--alpha-to-coverage") {
        checkAlphaToCoverage(renderer, window, *capture, *scene, msaa);
    } else if (mode == "--light-accumulation") {
        checkAccumulation(renderer, window, *capture, *scene, argv[2], msaa);
    } else if (mode == "--light-bloom") {
        checkLightBloom(renderer, window, *capture, *scene);
    } else if (mode == "--light-sources") {
        checkLightSources(renderer, window, *capture, *scene);
    } else if (mode == "--light-grid") {
        checkLightGrid(renderer, window, *capture, *scene, view, camera);
    } else if (mode == "--light-range") {
        checkLightRange(renderer, window, *capture, *scene, view, camera);
    } else if (mode == "--light-views") {
        checkLightViews(renderer, window, view, *scene, camera);
    } else if (tangents) {
        checkTangents(renderer, window, *capture, *scene);
    } else {
        checkLighting(renderer, window, *capture, *scene, mode == "--direct" ? nullptr : argv[2]);
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "Forward probe failed at " << error.what() << '\n';
        return 1;
    }
}
