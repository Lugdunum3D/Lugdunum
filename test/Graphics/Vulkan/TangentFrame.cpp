#include <array>
#include <iostream>
#include <stdexcept>
#include <string>

#include <lug/Core/Application.hpp>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/Material.hpp>
#include <lug/Graphics/Builder/Mesh.hpp>
#include <lug/Graphics/Builder/Scene.hpp>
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

class NormalApp final : public lug::Core::Application {
public:
    NormalApp() : Application{{"Tangent frames", {0, 1, 0}}} {
        auto& window = getRenderWindowInfo();
        window.allowReadback = true;
        window.windowInitInfo.width = 800;
        window.windowInitInfo.height = 320;
        auto& renderer = getGraphicsInfo().rendererInitInfo;
        renderer.displayMode = gfx::Renderer::DisplayMode::Normal;
        renderer.antialiasing = gfx::Renderer::Antialiasing::NoAA;
        renderer.bloomEnabled = false;
    }
    void onEvent(const lug::Window::Event&) override {}
    void onFrame(const lug::System::Time&) override {}
};

int run(int argc, char** argv) {
    NormalApp app;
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
    camera.setXMag(5.f);
    camera.setYMag(2.f);
    camera.setZNear(0.1f);
    camera.setZFar(10.f);
    auto eye = camera.build();
    CHECK(eye);
    scene->getRoot().attachCamera(eye);
    view.attachCamera(eye);
    gfx::Builder::Light light{renderer};
    light.setType(gfx::Render::Light::Type::Ambient);
    auto ambient = light.build();
    CHECK(ambient);
    scene->getRoot().attachLight(ambient);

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
    // Deliberately omit TANGENT so Forward reconstructs the frame.
    const std::array<Vec3, 4> points{{
        {-0.5f, -0.5f, -2.f}, {0.5f, -0.5f, -2.f}, {0.5f, 0.5f, -2.f}, {-0.5f, 0.5f, -2.f}
    }};
    for (int i = 0; i < 10; ++i) {
        const int column = i % 5;
        const float u = (column & 1) ? -0.5f : 0.5f;
        const float v = (column & 2) ? -0.5f : 0.5f;
        const bool back = i >= 5;
        std::array<lug::Math::Vec2f, 4> uv{{{-u, v}, {u, v}, {u, -v}, {-u, -v}}};
        if (column == 4) {
            // V = U / 2 + 1 / 4. Interpolation can leave a nonzero determinant.
            for (auto& coord : uv) {
                const float t = coord.x() * 0.5f + coord.y() * 0.25f;
                coord = {t, t * 0.5f + 0.25f};
            }
        }
        std::array<Vec3, 4> normals;
        normals.fill({0.f, 0.f, back ? -1.f : 1.f});
        std::array<uint16_t, 6> indices{{0, 1, 2, 0, 2, 3}};
        if (back) {
            indices = {{0, 2, 1, 0, 3, 2}};
        }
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
        add(Attribute::TexCoord, uv);
        auto mesh = builder.build();
        CHECK(mesh);
        auto* node = scene->createSceneNode("tile" + std::to_string(i));
        scene->getRoot().attachChild(*node);
        node->setPosition({static_cast<float>(column) - 2.f, back ? -0.5f : 0.5f, 0.f});
        if (column == 4) {
            node->scale({0.552f, 0.468f, 1.f});
        }
        node->attachMeshInstance(mesh, surface);
    }

    const auto draw = [&]() {
        lug::Window::Event event;
        while (window.pollEvent(event)) {
            CHECK(event.type != lug::Window::Event::Type::Close);
        }
        CHECK(renderer.beginFrame(lug::System::Time{16667}) == gfx::FrameStatus::Ready);
        CHECK(renderer.endFrame() == gfx::FrameStatus::Ready);
    };
    draw();
    CHECK(capture->request());
    Capture::Frame frame;
    for (int i = 0; !capture->tryTake(frame); ++i) {
        CHECK(i < 12);
        draw();
    }

    // Read signed normals before tone mapping. Decode the actual UNORM texel.
    const Vec3 n = lug::Math::normalize(Vec3{2.f * pixel[0] - 255.f, 2.f * pixel[1] - 255.f, 2.f * pixel[2] - 255.f});
    for (unsigned i = 0; i < 10; ++i) {
        const unsigned column = i % 5;
        std::array<float, 4> actual{};
        CHECK(frame.before.rgba((2 * column + 1) * frame.before.width / 10,
                                (2 * (i / 5) + 1) * frame.before.height / 4, actual));
        const float face = i >= 5 ? -1.f : 1.f;
        const Vec3 expected = column == 4 ? Vec3{0.f, 0.f, 1.f} :
            Vec3{face * ((column & 1) ? -n.x() : n.x()), face * ((column & 2) ? -n.y() : n.y()), n.z()};
        const Vec3 measured{actual[0], actual[1], actual[2]};
        const Vec3 delta = measured - expected;
        if (!(delta.length() < 0.001f)) {
            std::cerr << "Tile " << i << " normal " << actual[0] << " " << actual[1] << " " << actual[2] << '\n';
            return 1;
        }
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "Tangent frames failed at " << error.what() << '\n';
        return 1;
    }
}
