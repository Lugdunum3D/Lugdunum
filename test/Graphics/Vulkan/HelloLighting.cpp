#include "Application.hpp"
#include "MotionProbe.hpp"
#include <lug/Graphics/Scene/Node.hpp>
#include "../PbrColorReference.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>

namespace {
namespace vk = lug::Graphics::Vulkan;
using lug::Graphics::FrameStatus;
using Capture = vk::Render::ToneMappingCapture;
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

int run(int argc, char* argv[]) {
    Application app;
    app.getRenderWindowInfo().allowReadback = true;
    app.getRenderWindowInfo().windowInitInfo.width = 1280;
    app.getRenderWindowInfo().windowInitInfo.height = 720;
    std::string output;
    if (argc >= 3 && std::string{argv[argc - 2]} == "--export") {
        output = argv[argc - 1];
        argc -= 2;
    }
    const bool motion = argc == 2 && std::string(argv[1]) == "--motion";
    if (motion) {
        --argc;
        auto& info = app.getGraphicsInfo().rendererInitInfo;
        info.antialiasing = lug::Graphics::Renderer::Antialiasing::NoAA;
        info.temporal = lug::Graphics::Renderer::TemporalMode::MotionVectors;
    }
    CHECK(app.init(argc, argv));
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = static_cast<vk::Render::Window&>(*app.getWindow());
    auto& view = static_cast<vk::Render::View&>(*window.getRenderViews().front());
    auto* capture = view.getRenderTechnique()->getToneMappingCapture();
    CHECK(capture);
    if (!(renderer.getPhysicalDeviceInfo()->swapchain.capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {
        return 77;
    }
    // Exercise the ImGui BRDF LUT preview without changing reference captures.
    const bool showOverlay = !motion && argc == 1 && output.empty();
    const auto draw = [&]() {
        app.getInput().beginFrame();
        lug::Window::Event event;
        while (window.pollEvent(event)) {
            CHECK(event.type != lug::Window::Event::Type::Close);
        }
        const lug::System::Time elapsed{16667};
        CHECK(renderer.beginFrame(elapsed) == FrameStatus::Ready);
        if (showOverlay) {
            app.onFrame(elapsed);
        }
        CHECK(renderer.endFrame() == FrameStatus::Ready);
        const auto& stats = renderer.getRenderStats().frame;
        CHECK(stats.sceneDrawCalls == 1 && stats.skyBoxDrawCalls == 1);
    };
    draw();
    if (motion) {
        auto camera = view.getCamera();
        auto* eye = camera->getParent();
        draw();
        eye->translate({0.05f, 0.f, 0.f});
        draw();
        std::array<float, 4> pixel{};
        constexpr uint32_t x = 50, y = 64;
        const auto sky = vk::Render::MotionProbe::read(renderer, view);
        CHECK(sky.rgba(x, y, pixel));
        CHECK(std::abs(pixel[0]) < 2e-6f && std::abs(pixel[1]) < 2e-6f);
        const auto projection = camera->getProjectionMatrix();
        const auto previous = projection * camera->getViewMatrix();
        eye->rotate(0.025f, {0.f, 1.f, 0.f});
        draw();
        const auto moving = vk::Render::MotionProbe::read(renderer, view);
        CHECK(moving.rgba(x, y, pixel));
        const float u = (x + .5f) / moving.width, v = (y + .5f) / moving.height;
        auto ray = projection.inverse() * lug::Math::Vec4f{2.f * u - 1.f, 1.f - 2.f * v, 1.f, 1.f};
        ray.w() = 0.f;
        const auto direction = camera->getViewMatrix().inverse() * ray;
        // Unproject a direction rather than a world-space point.
        const auto projected = previous * direction;
        const float du = .5f * (projected.x() / projected.w() + 1.f) - u;
        const float dv = .5f * (1.f - projected.y() / projected.w()) - v;
        std::cout << "Sky px " << pixel[0] * moving.width << "," << pixel[1] * moving.height
                  << " expected " << du * moving.width << "," << dv * moving.height << '\n';
        CHECK(std::abs(du * moving.width) > 1.f);
        CHECK(std::abs(pixel[0] - du) * moving.width < .05f && std::abs(pixel[1] - dv) * moving.height < .05f);
        return 0;
    }
    CHECK(capture->request(Capture::Mode::WithBackground));
    Capture::Frame frame;
    draw();
    for (int i = 0; !capture->tryTake(frame); ++i) {
        CHECK(i < 10 && capture->getState() == Capture::State::Submitted);
        draw();
    }
    if (showOverlay) {
        CHECK(renderer.getBrdfLut() && renderer.getRenderStats().frame.guiDrawCalls > 0);
    }
    const auto has = [&](const std::string& arg) {
        return std::find(argv + 1, argv + argc, arg) != argv + argc;
    };
    using AA = lug::Graphics::Renderer::Antialiasing;
    CHECK(renderer.getAntialiasing() == (has("--no-msaa") ? AA::NoAA : AA::MSAA4X));
    CHECK(frame.bloomEnabled == has("--reference=pex"));
    CHECK(renderer.getBlurThreshold() == (has("--reference=pex") ? 1.f : 0.5f));
    const auto& image = frame.after;
    CHECK(image.width == 1280 && image.height == 720);
    std::ofstream file;
    if (!output.empty()) {
        file.open(output, std::ios::binary);
        CHECK(file);
        file << "P6\n" << image.width << ' ' << image.height << "\n255\n";
    }
    // The sky must reach the HDR scene. The final transfer must not add the diagnostic
    // attachment a second time, including at partially covered samples.
    unsigned skyPixels = 0;
    for (uint32_t y = 0; y < image.height; y += 3) {
        for (uint32_t x = 0; x < image.width; x += 3) {
            std::array<float, 4> sky{}, scene{}, display{};
            CHECK(frame.background.rgba(x, y, sky));
            if (sky[0] + sky[1] + sky[2] == 0.f) continue;
            CHECK(frame.before.rgba(x, y, scene) && image.rgba(x, y, display));
            for (size_t c = 0; c < 3; ++c) {
                CHECK(scene[c] + 0.005f >= sky[c]);
                CHECK(std::abs(pbr::evaluateOutput(scene[c], 0.).sdr - pbr::quantizeUnorm8(display[c])) <= 1);
            }
            ++skyPixels;
        }
    }
    CHECK(skyPixels > 1000);
    // A missing IBL can leave just the emissive texture on a black helmet.
    unsigned lit = 0;
    for (uint32_t y = 0; y < image.height; ++y) {
        for (uint32_t x = 0; x < image.width; ++x) {
            std::array<float, 4> rgb{};
            if (x >= 580 && x < 700 && y >= 300 && y < 420) {
                CHECK(frame.before.rgba(x, y, rgb));
                if (rgb[0] + rgb[1] + rgb[2] > 0.03f) {
                    ++lit;
                }
            }
            if (!output.empty()) {
                CHECK(image.rgba(x, y, rgb));
                for (int c = 0; c < 3; ++c) {
                    file.put(static_cast<char>(static_cast<unsigned char>(rgb[c] * 255.f + 0.5f)));
                }
            }
        }
    }
    if (!output.empty()) {
        file.close();
        CHECK(file.good());
    }
    std::cout << "Hello center lit=" << lit << "/14400 bloom=" << frame.bloomEnabled << '\n';
    CHECK(lit > 4320);
    return 0;
}
} // namespace

int main(int argc, char* argv[]) {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
