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
    explicit ProbeApp(bool tangents) : Application{{"Forward probes", {0, 1, 0}}} {
        auto& window = getRenderWindowInfo();
        window.allowReadback = true;
        window.windowInitInfo.width = tangents ? 1120 : 501;
        window.windowInitInfo.height = tangents ? 320 : 501;
        auto& renderer = getGraphicsInfo().rendererInitInfo;
        renderer.displayMode = tangents ? gfx::Renderer::DisplayMode::Normal : gfx::Renderer::DisplayMode::Full;
        renderer.antialiasing = gfx::Renderer::Antialiasing::NoAA;
        renderer.bloomEnabled = false;
    }
    void onEvent(const lug::Window::Event&) override {}
    void onFrame(const lug::System::Time&) override {}
};

Capture::Frame readFrame(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture) {
    const auto draw = [&]() {
        lug::Window::Event event;
        while (window.pollEvent(event)) {
            CHECK(event.type != lug::Window::Event::Type::Close);
        }
        CHECK(renderer.beginFrame(lug::System::Time{16667}) == gfx::FrameStatus::Ready);
        CHECK(renderer.endFrame() == gfx::FrameStatus::Ready);
    };
    draw();
    CHECK(capture.request());
    Capture::Frame frame;
    for (int i = 0; !capture.tryTake(frame); ++i) {
        CHECK(i < 12);
        draw();
    }
    return frame;
}

auto buildQuad(vk::Renderer& renderer, const std::array<Vec3, 4>& points, const std::array<Vec3, 4>& normals,
               const std::array<uint16_t, 6>& indices, const std::array<lug::Math::Vec2f, 4>* uv = nullptr,
               const lug::Math::Vec4f* tangent = nullptr) {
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
    if (tangent) {
        const std::array<lug::Math::Vec4f, 4> directions{{*tangent, *tangent, *tangent, *tangent}};
        add(Attribute::Tangent, directions);
        return builder.build();
    }
    return builder.build();
}

void checkTangents(vk::Renderer& renderer, vk::Render::Window& window, Capture& capture, gfx::Scene::Scene& scene) {
    gfx::Builder::Light light{renderer};
    light.setType(gfx::Render::Light::Type::Ambient);
    auto ambient = light.build();
    CHECK(ambient);
    scene.getRoot().attachLight(ambient);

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
    gfx::Builder::Light light{renderer};
    light.setType(ibl ? gfx::Render::Light::Type::Ambient : gfx::Render::Light::Type::Directional);
    // Oblique incidence distinguishes Schlick at V.H from both N.V and a constant F0.
    const Vec3 l{0.96f, 0.f, -0.28f};
    light.setDirection({-l.x(), -l.y(), -l.z()});
    const float power = ibl ? 0.f : 1.f;
    light.setColor({power, power, power, 1.f});
    auto lamp = light.build();
    CHECK(lamp);
    scene.getRoot().attachLight(lamp);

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

int run(int argc, char** argv) {
    const bool tangents = argc == 1;
    const bool direct = argc == 2 && std::string(argv[1]) == "--direct";
    CHECK(tangents || direct || (argc == 3 && std::string(argv[1]) == "--ibl"));
    ProbeApp app{tangents};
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
    camera.setType(gfx::Builder::Camera::Type::Orthographic);
    camera.setXMag(tangents ? 9.f : 3.f);
    camera.setYMag(tangents ? 2.f : 3.f);
    camera.setZNear(0.1f);
    camera.setZFar(10.f);
    auto eye = camera.build();
    CHECK(eye);
    scene->getRoot().attachCamera(eye);
    view.attachCamera(eye);
    if (tangents) {
        checkTangents(renderer, window, *capture, *scene);
    } else {
        checkLighting(renderer, window, *capture, *scene, direct ? nullptr : argv[2]);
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
