#include "../PbrColorReference.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

#include <lug/Core/Application.hpp>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/Material.hpp>
#include <lug/Graphics/Builder/Mesh.hpp>
#include <lug/Graphics/Builder/Scene.hpp>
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
using Capture = vk::Render::ToneMappingCapture;
using Vec3 = lug::Math::Vec3f;
constexpr uint32_t width = 1280;
constexpr uint32_t height = 720;
constexpr uint32_t radius = 8;
constexpr uint32_t patchWidth = width / pbr::chartSide;
constexpr uint32_t patchHeight = height / pbr::chartSide;
static_assert(width % pbr::chartSide == 0 && height % pbr::chartSide == 0, "Use whole pixels per patch");
static_assert(2 * radius < patchWidth && 2 * radius < patchHeight, "Keep the probe inside each patch");

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

class ChartApp final : public lug::Core::Application {
public:
    ChartApp() : Application{{"Emissive chart", {0, 1, 0}}} {
        auto& window = getRenderWindowInfo();
        window.windowInitInfo.title = "Lugdunum / Emissive chart test";
        window.windowInitInfo.width = width;
        window.windowInitInfo.height = height;
        window.allowReadback = true;
        auto& renderer = getGraphicsInfo().rendererInitInfo;
        renderer.antialiasing = gfx::Renderer::Antialiasing::NoAA;
        renderer.bloomEnabled = false;
    }

    void onEvent(const lug::Window::Event&) override {}
    void onFrame(const lug::System::Time&) override {}
};

gfx::Resource::SharedPtr<gfx::Scene::Scene> createChart(gfx::Renderer& renderer, vk::Render::View& view) {
    auto scene = gfx::Builder::Scene{renderer}.build();
    CHECK(scene);
    const std::array<Vec3, 4> positions{{
        {-0.5f, -0.5f, 0.f}, {0.5f, -0.5f, 0.f}, {0.5f, 0.5f, 0.f}, {-0.5f, 0.5f, 0.f}
    }};
    std::array<Vec3, 4> normals;
    normals.fill({0.f, 0.f, 1.f});
    const std::array<uint16_t, 6> indices{{0, 1, 2, 0, 2, 3}};
    gfx::Builder::Mesh mesh{renderer};
    auto* quad = mesh.addPrimitiveSet();
    using Primitive = gfx::Render::Mesh::PrimitiveSet;
    using Attribute = Primitive::Attribute::Type;
    quad->setMode(Primitive::Mode::Triangles);
    const auto addBuffer = [quad](Attribute type, const auto& values) {
        quad->addAttributeBuffer(values.data(), sizeof(values[0]), static_cast<uint32_t>(values.size()), type);
    };
    addBuffer(Attribute::Indice, indices);
    addBuffer(Attribute::Position, positions);
    addBuffer(Attribute::Normal, normals);
    auto patch = mesh.build();
    CHECK(patch);

    gfx::Builder::Material material{renderer};
    material.setBaseColorFactor({0.f, 0.f, 0.f, 1.f});
    material.setMetallicFactor(0.f);
    material.setRoughnessFactor(1.f);
    constexpr float center = (pbr::chartSide - 1) * 0.5f;
    for (size_t i = 0; i < pbr::chart.size(); ++i) {
        const auto& rgb = pbr::chart[i];
        material.setEmissiveFactor({static_cast<float>(rgb[0]), static_cast<float>(rgb[1]), static_cast<float>(rgb[2])});
        auto surface = material.build();
        CHECK(surface);
        auto* node = scene->createSceneNode("patch" + std::to_string(i));
        scene->getRoot().attachChild(*node);
        node->setPosition({static_cast<float>(i % pbr::chartSide) - center,
                           center - static_cast<float>(i / pbr::chartSide), 0.f});
        node->attachMeshInstance(patch, surface);
    }

    // Forward draws once per light batch. A black ambient light keeps the
    // normal material path active without evaluating a direct lighting BRDF.
    gfx::Builder::Light ambient{renderer};
    ambient.setType(gfx::Render::Light::Type::Ambient);
    ambient.setColor({0.f, 0.f, 0.f, 1.f});
    auto light = ambient.build();
    CHECK(light);
    scene->getRoot().attachLight(light);

    gfx::Builder::Camera builder{renderer};
    builder.setType(gfx::Builder::Camera::Type::Orthographic);
    builder.setXMag(pbr::chartSide);
    builder.setYMag(pbr::chartSide);
    builder.setZNear(0.1f);
    builder.setZFar(10.f);
    auto camera = builder.build();
    CHECK(camera);
    auto* eye = scene->createSceneNode("camera");
    scene->getRoot().attachChild(*eye);
    eye->attachCamera(camera);
    eye->setPosition({0.f, 0.f, 2.f});
    camera->lookAt({0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, gfx::Node::TransformSpace::World);
    view.attachCamera(camera);
    view.setClearColor({0.f, 0.f, 0.f});
    return scene;
}

struct MaxErrors {
    int storage{0};
    int mapping{0};
    int pipeline{0};
};

void checkPixel(const Capture::Frame& frame, uint32_t patch, uint32_t x, uint32_t y, MaxErrors& errors) {
    const auto& rgb = pbr::chart[patch];
    std::array<float, 4> input{}, background{}, output{};
    CHECK(frame.before.rgba(x, y, input) && frame.background.rgba(x, y, background) && frame.after.rgba(x, y, output));
    // Forward clears alpha to one and writes zero to the skybox attachment
    // under geometry. Even a black patch must be covered.
    if (background[3] != 0.f) {
        std::cerr << "Uncovered patch " << patch << " at (" << x << "," << y << ")\n";
        throw std::runtime_error("missing geometry");
    }
    for (size_t c = 0; c < 3; ++c) {
        const int stored = pbr::quantizeUnorm8(input[c]);
        const int finalCode = pbr::quantizeUnorm8(output[c]);
        const auto expected = pbr::evaluateLegacyPipeline(rgb[c]);
        const int storageError = std::abs(stored - pbr::quantizeUnorm8(rgb[c]));
        // Evaluate the pass from the measured input independently of the material.
        const int mapped = pbr::compositeUnorm8(pbr::evaluateOutput(input[c], 0.), background[c]);
        const int mappingError = std::abs(finalCode - mapped);
        const int pipelineError = std::abs(finalCode - expected.sdr);
        errors.storage = std::max(errors.storage, storageError);
        errors.mapping = std::max(errors.mapping, mappingError);
        errors.pipeline = std::max(errors.pipeline, pipelineError);
        // Accept either nearest code at a half step, never 254 for a saturated source.
        if (background[c] != 0.f || std::abs(stored - std::min(1., rgb[c]) * 255.) > 0.5 ||
            mappingError > 1 || pipelineError > 1) {
            std::cerr << "Patch " << patch << " at (" << x << "," << y << ") channel " << "RGB"[c]
                      << " source=" << rgb[c] << " stored=" << stored << " expected=" << expected.stored * 255.
                      << " background=" << background[c] << " output=" << finalCode << " mapped=" << mapped
                      << " end-to-end=" << int(expected.sdr) << '\n';
            throw std::runtime_error("emissive chart mismatch");
        }
    }
}

void checkChart(const Capture::Frame& frame) {
    CHECK(!frame.bloomEnabled);
    for (const auto* plane : {&frame.before, &frame.background, &frame.after}) {
        CHECK(plane->width == width && plane->height == height && plane->bytes.size() == width * height * 4);
        CHECK(plane->format == VK_FORMAT_B8G8R8A8_UNORM || plane->format == VK_FORMAT_R8G8B8A8_UNORM);
    }

    MaxErrors errors;
    size_t pixels = 0;
    std::cout << "Frame " << frame.frameNumber << " " << width << "x" << height
              << " VkFormat=" << frame.before.format << " -> " << frame.after.format << " at 0 EV\n"
              << "Patch  linear RGB -> stored RGB8 -> output RGB8\n";
    for (uint32_t patch = 0; patch < pbr::chart.size(); ++patch) {
        const auto& rgb = pbr::chart[patch];
        const uint32_t cx = (patch % pbr::chartSide) * patchWidth + patchWidth / 2;
        const uint32_t cy = (patch / pbr::chartSide) * patchHeight + patchHeight / 2;
        for (uint32_t y = cy - radius; y < cy + radius; ++y) {
            for (uint32_t x = cx - radius; x < cx + radius; ++x) {
                checkPixel(frame, patch, x, y, errors);
                ++pixels;
            }
        }
        std::cout << patch << "  " << rgb[0] << "," << rgb[1] << "," << rgb[2];
        for (const auto* plane : {&frame.before, &frame.after}) {
            std::array<float, 4> pixel{};
            CHECK(plane->rgba(cx, cy, pixel));
            std::cout << " -> " << int(pbr::quantizeUnorm8(pixel[0])) << "," << int(pbr::quantizeUnorm8(pixel[1]))
                      << "," << int(pbr::quantizeUnorm8(pixel[2]));
        }
        std::cout << '\n';
    }
    std::cout << "PASS patches=" << pbr::chart.size() << " pixels=" << pixels << " max errors: storage=" << errors.storage
              << " mapping=" << errors.mapping << " end-to-end=" << errors.pipeline << '\n';
}

int run(int argc, char* argv[]) {
    ChartApp app;
    CHECK(app.init(argc, argv));
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = static_cast<vk::Render::Window&>(*app.getWindow());
    CHECK(window.getRenderViews().size() == 1);
    auto& view = static_cast<vk::Render::View&>(*window.getRenderViews().front());
    const auto& device = *renderer.getPhysicalDeviceInfo();
    std::cout << "Emissive chart on " << device.properties.deviceName << '\n';
    if (!(device.swapchain.capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {
        std::cout << "SKIP surface cannot transfer presentation images\n";
        return 77;
    }

    const auto scene = createChart(renderer, view);
    const auto draw = [&]() {
        lug::Window::Event event;
        while (window.pollEvent(event)) {
            CHECK(event.type != lug::Window::Event::Type::Close);
        }
        CHECK(renderer.beginFrame(lug::System::Time{16667}));
        CHECK(renderer.endFrame());
        const auto& stats = renderer.getRenderStats().frame;
        CHECK(stats.sceneDrawCalls == pbr::chart.size() && stats.triangles == 2 * pbr::chart.size());
        CHECK(!stats.guiDrawCalls && !stats.shadowDrawCalls && !stats.skyBoxDrawCalls);
        CHECK(stats.postProcessDrawCalls == 1);
        return stats.frameNumber;
    };

    draw();
    auto* capture = view.getRenderTechnique()->getToneMappingCapture();
    CHECK(capture && capture->isSupported() && capture->request(Capture::Mode::WithBackground));
    const auto number = draw();
    Capture::Frame frame;
    for (int i = 0; !capture->tryTake(frame); ++i) {
        CHECK(i < 10 && capture->getState() == Capture::State::Submitted);
        draw();
    }
    CHECK(frame.frameNumber == number && capture->getState() == Capture::State::Idle);
    checkChart(frame);
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "Emissive chart failed at " << error.what() << '\n';
        return 1;
    }
}
