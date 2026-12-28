#include "Application.hpp"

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
    const bool showOverlay = argc == 1 && output.empty();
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
    CHECK(frame.bloomEnabled == (argc == 1 || has("--reference=pex")));
    CHECK(renderer.getBlurThreshold() == (has("--reference=pex") ? 1.f : 0.5f));
    const auto& image = frame.after;
    CHECK(image.width == 1280 && image.height == 720);
    std::ofstream file;
    if (!output.empty()) {
        file.open(output, std::ios::binary);
        CHECK(file);
        file << "P6\n" << image.width << ' ' << image.height << "\n255\n";
    }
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
