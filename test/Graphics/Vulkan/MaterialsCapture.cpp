#include "Application.hpp"
#include "MaterialsCaptureReport.hpp"
#include "CaptureWindow.hpp"
#include "GpuProfilerProbe.hpp"
#include "SwapchainFrameTest.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <lug/Graphics/Vulkan/API/Queue.hpp>

#include <imgui.h>
#include <lug/Graphics/Render/Camera/Camera.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Fence.hpp>
#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>

void testFrameStatus(Application& app);
#if defined(LUG_SYSTEM_WINDOWS)
int testMaterialsViews(Application& app, const char* title, bool msaa);
void testSwapchainResources(Application& app, const char* title);
void testWindowMinimization(Application& app, HWND hwnd, bool msaa);
#endif

namespace {

namespace vk = lug::Graphics::Vulkan;
using lug::Graphics::FrameStatus;
using Capture = vk::Render::ToneMappingCapture;
using Readback = vk::Render::ImageReadback;
using State = Capture::State;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

// Read the normal output in a separate submission while paired capture is idle.
// Only this test waits for a dedicated fence before handing the image to ImGui.
Readback::Pixels reference(vk::Renderer& renderer, vk::Render::Window& window) {
    const auto& device = renderer.getDevice();
    const auto* family = device.getQueueFamily(VK_QUEUE_GRAPHICS_BIT);
    const auto* queue = device.getQueue("queue_graphics");
    CHECK(family && queue);
    vk::API::CommandPool pool;
    vk::API::Builder::CommandPool poolBuilder{device, *family};
    CHECK(poolBuilder.build(pool));
    vk::API::CommandBuffer commands;
    vk::API::Builder::CommandBuffer recorder{device, pool};
    CHECK(recorder.build(commands));
    vk::API::Fence fence;
    vk::API::Builder::Fence fenceBuilder{device};
    CHECK(fenceBuilder.build(fence));

    CHECK(renderer.beginFrame(lug::System::Time{16667}) == FrameStatus::Ready);
    CHECK(window.render());
    for (auto& view : window.getRenderViews()) {
        CHECK(view->endFrame());
    }

    Readback probe{device};
    Readback::Pixels pixels;
    const Readback::Access write{VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
    const Readback::Access gui{write.stages, write.access | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT};
    CHECK(commands.begin());
    CHECK(probe.record(commands, window.getCurrentImage(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, write, gui));
    CHECK(commands.end());
    CHECK(queue->submit(commands, {}, {}, {}, static_cast<VkFence>(fence)));
    probe.submitted(fence);
    CHECK(fence.wait() && probe.tryRead(pixels) == VK_SUCCESS);
    CHECK(window.endFrame() == FrameStatus::Ready);
    return pixels;
}

void checkCenters(const Capture::Frame& frame, vk::Render::View& view, bool textured) {
    // Project the centers using the captured extent, including unread frames
    // retrieved after a same-aspect resize. Silhouettes include the background.
    const auto camera = view.getCamera();
    const auto transform = camera->getProjectionMatrix() * camera->getViewMatrix();
    const auto right = transform * lug::Math::Vec4f{materials::scene::spacing, 0.f, 0.f, 1.f};
    const float step = textured ? 0.f : 0.5f * frame.before.width * right.x() / right.w();
    const int side = textured ? 1 : materials::scene::gridSide;
    int maxError = 0;
    for (int sphere = 0; sphere < side * side; ++sphere) {
        const auto cx = static_cast<uint32_t>(0.5f * frame.before.width + (sphere % side - side / 2) * step);
        const auto cy = static_cast<uint32_t>(0.5f * frame.before.height + (sphere / side - side / 2) * step);
        CHECK(cx >= 8 && cy >= 8 && cx <= frame.before.width - 8 && cy <= frame.before.height - 8);
        for (uint32_t y = cy - 8; y < cy + 8; ++y) {
            for (uint32_t x = cx - 8; x < cx + 8; ++x) {
                std::array<float, 4> input{}, output{};
                CHECK(frame.before.rgba(x, y, input) && frame.after.rgba(x, y, output));
                for (size_t i = 0; i < 3; ++i) {
                    const auto expected = pbr::evaluateOutput(input[i], 0.).sdr;
                    const auto actual = pbr::quantizeUnorm8(output[i]);
                    maxError = std::max(maxError, std::abs(actual - expected));
                }
            }
        }
    }
    std::cout << "Frame " << frame.frameNumber << " " << frame.before.width << "x" << frame.before.height
              << " bloom=" << frame.bloomEnabled << " pixels=" << side * side * 256 << " center max error=" << maxError << '\n';
    CHECK(maxError <= 1);
}

int run(int argc, char* argv[]) {
    const auto option = [&](const std::string& name) {
        return std::find(argv + 1, argv + argc, name) != argv + argc;
    };
    const bool enabled = !option("--disabled");
    const bool msaa = option("--msaa");
    const bool textured = option("--textured");
    const bool dynamic = option("--dynamic-image-count");
    std::string exportDirectory;
    for (int i = 1; i < argc; ++i) {
        if (std::string{argv[i]} == "--export") {
            CHECK(enabled && i + 1 < argc);
            exportDirectory = argv[++i];
            CHECK(!exportDirectory.empty());
        }
    }
    Application app;
    app.getRenderWindowInfo().allowReadback = enabled && !option("--minimize");
    constexpr char title[] = "Lugdunum Materials capture test";
    app.getRenderWindowInfo().windowInitInfo.title = title;
    if (option("--swapchain-resources")) {
        // A title bar imposes a minimum client width on Windows.
        app.getRenderWindowInfo().windowInitInfo.style = lug::Window::Style::None;
    }
    using AA = lug::Graphics::Renderer::Antialiasing;
    app.getGraphicsInfo().rendererInitInfo.antialiasing = msaa ? AA::MSAA4X : AA::NoAA;
    if (option("--bloom-image-count") || dynamic) {
        app.getGraphicsInfo().rendererInitInfo.gpuProfiling = option("--profile");
    }
    CHECK(app.init(argc, argv));

    if (option("--frame-status")) {
        testFrameStatus(app);
        return 0;
    }

#if defined(LUG_SYSTEM_WINDOWS)
    if (option("--two-views")) {
        return testMaterialsViews(app, title, msaa);
    }
    if (option("--minimize")) {
        testWindowMinimization(app, captureTest::findWindow(title), msaa);
        return 0;
    }
#endif

    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = static_cast<vk::Render::Window&>(*app.getWindow());
    auto& view = static_cast<vk::Render::View&>(*window.getRenderViews().front());
    auto* probe = view.getRenderTechnique()->getToneMappingCapture();
    CHECK(probe);
    auto& capture = *probe;
    std::unique_ptr<GpuProfilerProbe> timings;
    if (option("--bloom-image-count") || dynamic) {
        CHECK(renderer.getInfo().gpuProfiling == option("--profile"));
        if (option("--profile") && !GpuProfilerProbe::supported(renderer)) {
            std::cout << "SKIP graphics timestamps unavailable\n";
            return 77;
        }
        timings = std::make_unique<GpuProfilerProbe>(renderer, window);
    }
    constexpr auto full = Capture::Mode::WithBackground;
    std::cout << "Materials " << (textured ? "textured" : "grid") << " MSAA=" << (msaa ? 4 : 1)
              << " on " << renderer.getPhysicalDeviceInfo()->properties.deviceName << '\n';

    const lug::System::Time elapsed{16667};
    const auto present = [&](bool overlay) {
        if (overlay) {
            app.onFrame(elapsed);
            ImGui::GetForegroundDrawList()->AddRectFilled({0, 0}, {160, 160}, IM_COL32(255, 0, 255, 255));
        }
        const bool capturing = capture.getState() == State::Requested;
        CHECK(renderer.endFrame() == FrameStatus::Ready);
        if (timings) timings->presented(capturing);
        const auto& stats = renderer.getRenderStats().frame;
        CHECK(stats.sceneDrawCalls == (textured ? 1u : 49u));
        if (overlay) {
            CHECK(stats.guiDrawCalls > 0);
        }
        return stats.frameNumber;
    };

    const auto draw = [&](bool overlay = false) {
        app.getInput().beginFrame();
        lug::Window::Event event;
        while (window.pollEvent(event)) {
            CHECK(event.type != lug::Window::Event::Type::Close);
        }
        CHECK(renderer.beginFrame(elapsed) == FrameStatus::Ready);
        return present(overlay);
    };

    const auto firstFrame = draw();
#if defined(LUG_SYSTEM_WINDOWS)
    if (option("--rebuild-failure")) {
        testSwapchainRebuildFailure(app);
        return 0;
    }
    if (option("--image-count")) {
        const auto* context = ImGui::GetCurrentContext();
        const auto original = static_cast<VkSwapchainKHR>(window.getSwapchain());
        const bool exercised = testSwapchainFrameCount(app);
        CHECK(ImGui::GetCurrentContext() == context);
        CHECK(static_cast<VkSwapchainKHR>(window.getSwapchain()) == original);
        CHECK(draw(true) == firstFrame + 1);
        std::cout << "Materials resumed with " << renderer.getRenderStats().frame.sceneDrawCalls << " draws and ImGui\n";
        return exercised ? 0 : 77;
    }
#endif
    const auto& output = window.getSwapchain().getImages().front();
    CHECK(output.isSwapchainImage() && !output.getDeviceMemory());
    if (!enabled) {
        CHECK(!(output.getUsage() & VK_IMAGE_USAGE_TRANSFER_SRC_BIT));
        CHECK(!capture.isSupported() && !capture.request() && !capture.request(full));
        draw(true);
        std::cout << "PASS normal presentation without readback\n";
        return 0;
    }
    if (!(renderer.getPhysicalDeviceInfo()->swapchain.capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {
        CHECK(!capture.isSupported() && !capture.request() && !capture.request(full));
        std::cout << "SKIP surface cannot transfer presentation images\n";
        return 77;
    }
    CHECK(capture.isSupported() && capture.getState() == State::Idle);

#if defined(LUG_SYSTEM_WINDOWS)
    if (option("--swapchain-resources")) {
        testSwapchainResources(app, title);
        return 0;
    }
#endif

    if (option("--timings")) {
        const auto& queue = *renderer.getDevice().getQueue("queue_graphics");
        const auto family = queue.getQueueFamily()->getIdx();
        if (!renderer.getPhysicalDeviceInfo()->queueFamilies[family].timestampValidBits) {
            std::cout << "SKIP graphics timestamps unavailable\n";
            return 77;
        }
        // Alternate the effect while the preceding swapchain images are still in flight.
        // Also insert readbacks, whose timestamps must never reach a benchmark.
        std::vector<int> submitted(firstFrame + 1, -1);
        submitted[firstFrame] = renderer.isBloomEnabled() ? 1 : 0;
        unsigned seen[2]{};
        const auto checkFrames = [&]() {
            const auto before = seen[0] + seen[1];
            for (int i = 0; i < 24; ++i) {
                const bool bloom = (i % 2 == 0);
                renderer.isBloomEnabled(bloom);
                const bool readback = i == 5;
                if (readback) {
                    CHECK(capture.request(full));
                }
                const auto id = draw(i % 3 == 0);
                CHECK(id == submitted.size());
                submitted.push_back(readback ? -1 : static_cast<int>(bloom));
                const auto& gpu = renderer.getRenderStats().frame.gpu;
                if (!gpu.frameNumber) {
                    CHECK(!gpu.viewCount && !gpu.viewMs);
                    continue;
                }
                CHECK(gpu.frameNumber < id && gpu.viewCount == 1 && gpu.shadowPasses == 0);
                auto& expected = submitted[gpu.frameNumber];
                CHECK(expected >= 0 && gpu.bloomPasses == static_cast<unsigned>(expected));
                CHECK(gpu.resolvePasses == static_cast<unsigned>(msaa));
                CHECK(gpu.viewMs >= gpu.forwardMs && gpu.forwardMs > 0. && std::isfinite(gpu.viewMs));
                CHECK(gpu.toneMappingMs > 0. && gpu.toneMappingMs <= gpu.viewMs);
                CHECK(gpu.sceneMs == gpu.forwardMs && std::abs(gpu.sceneMs - gpu.geometryMs - gpu.resolveMs) < 1.e-6);
                CHECK(msaa ? gpu.resolveMs > 0. : gpu.resolveMs == 0.);
                CHECK(expected ? gpu.bloomMs > 0. : gpu.bloomMs == 0.);
                ++seen[expected];
                expected = -1; // also reject duplicates
            }
            Capture::Frame result;
            CHECK(capture.tryTake(result));
            CHECK(seen[0] + seen[1] > before);
        };
        checkFrames();
#if defined(LUG_SYSTEM_WINDOWS)
        captureTest::resizeWindow(title, 960, 540);
        checkFrames();
        captureTest::resizeWindow(title, 1280, 720);
        checkFrames();
#endif
        CHECK(seen[0] && seen[1]);
        std::cout << "PASS complete view timings, bloom off=" << seen[0] << " on=" << seen[1] << '\n';
        return 0;
    }

    const auto take = [&](uint64_t number, bool bloom, uint32_t width = 1280, uint32_t height = 720) {
        Capture::Frame result;
        for (int i = 0; !capture.tryTake(result); ++i) {
            CHECK(i < 10 && capture.getState() == State::Submitted);
            draw();
        }
        CHECK(capture.getState() == State::Idle && !capture.tryTake(result));
        CHECK(result.frameNumber == number && result.bloomEnabled == bloom);
        CHECK(result.before.width == width && result.after.width == width);
        CHECK(result.before.height == height && result.after.height == height);
        CHECK(result.before.format == window.getSwapchain().getFormat().format);
        CHECK(result.after.format == window.getSwapchain().getFormat().format);
        checkCenters(result, view, textured);
        return result;
    };

    const auto checkFull = [&](const Capture::Frame& frame, bool save = false, int azimuth = -1) {
        const auto report = materials::capture::analyze(frame);
        std::cout << "Full-image frame=" << frame.frameNumber << " pixels=" << report.difference.size()
                  << " exact=" << report.exact << " max=" << report.maxError << " overOne=" << report.overTolerance
                  << " noBackground=" << report.withoutBackgroundOverTolerance
                  << " partial=" << report.partial << " partialOver=" << report.partialOverTolerance << '\n';
        if (save && !exportDirectory.empty()) {
            materials::capture::exportFrame(exportDirectory, frame, report, textured, msaa, azimuth,
                                             renderer.getPhysicalDeviceInfo()->properties);
        }
        CHECK(report.overTolerance == 0);
        CHECK(report.withoutBackgroundOverTolerance > 0);
        CHECK((report.partial > 0) == msaa);
        if (!textured && !frame.bloomEnabled) {
            std::array<float, 4> background{}, output{};
            CHECK(frame.background.rgba(0, 0, background) && frame.after.rgba(0, 0, output));
            const int clear[] = {3, 4, 6};
            const int composed[] = {46, 53, 65};
            for (size_t i = 0; i < 3; ++i) {
                CHECK(pbr::quantizeUnorm8(background[i]) == clear[i]);
                CHECK(std::abs(pbr::quantizeUnorm8(output[i]) - composed[i]) <= 1);
            }
        }
    };

#if defined(LUG_SYSTEM_WINDOWS)
    const auto checkIdenticalCaptures = [](const Capture::Frame& before, const Capture::Frame& after) {
        const auto checkPlane = [&](const Readback::Pixels& a, const Readback::Pixels& b) {
            CHECK(a.width == before.after.width && a.height == before.after.height);
            CHECK(b.width == a.width && b.height == a.height && b.format == a.format);
            CHECK(!a.bytes.empty() && a.bytes == b.bytes);
        };
        checkPlane(before.before, after.before);
        checkPlane(before.background, after.background);
        checkPlane(before.after, after.after);
    };

    if (option("--bloom-image-count") || dynamic) {
        struct Step { uint32_t minimum; State pending; };
        const Step steps[] = {{3, State::Submitted}, {2, State::Submitted}, {3, State::Requested}, {4, State::Submitted},
                              {2, State::Ready}, {4, State::Requested}, {3, State::Submitted}};
        unsigned changes = 0;
        for (bool bloom : {true, false}) {
            renderer.isBloomEnabled(bloom);
            for (const auto& step : steps) {
                const auto count = window.getSwapchain().getImages().size();
                for (size_t i = 0; i <= count; ++i) draw();
                CHECK(capture.request(full));
                const auto id = draw();
                CHECK(capture.getState() == State::Submitted);
                Capture::Frame before;
                if (step.pending == State::Requested) {
                    before = take(id, bloom);
                    CHECK(capture.request(full));
                } else if (step.pending == State::Ready) {
                    for (int i = 0; capture.getState() == State::Submitted; ++i) {
                        CHECK(i < 10);
                        draw();
                    }
                }
                CHECK(capture.getState() == step.pending);
                const auto last = renderer.getRenderStats().frame.frameNumber;
                bool supported = true;
                if (dynamic) {
                    app.getInput().beginFrame();
                    beginSwapchainFrame(app, title, {step.minimum, 0, 0, step.pending == State::Ready});
                } else {
                    supported = replaceBloomSwapchain(app, step.minimum);
                }
                if (supported) timings->recreated();
                if (step.pending != State::Requested) {
                    if (supported) CHECK(capture.getState() == State::Ready);
                    before = take(id, bloom);
                    CHECK(capture.request(full));
                }
                CHECK(capture.getState() == State::Requested);
                const auto resumed = dynamic ? present(false) : draw();
                if (supported) CHECK(resumed == last + 1);
                const auto& stats = renderer.getRenderStats().frame;
                CHECK(stats.shadowLayers == 0);
                CHECK(bloom ? stats.postProcessDrawCalls > 1 : stats.postProcessDrawCalls == 1);
                const auto after = take(resumed, bloom);
                checkIdenticalCaptures(before, after);
                draw(true);
                if (renderer.getInfo().gpuProfiling) {
                    // The resumed frame is a capture. Wait for a later ordinary
                    // frame to come back, without forcing any queue to idle.
                    for (int i = 0; !renderer.getRenderStats().frame.gpu.frameNumber; ++i) {
                        CHECK(i < 12);
                        draw();
                    }
                }
                if (!supported) continue;
                changes += window.getSwapchain().getImages().size() != count;
                const char* state = step.pending == State::Submitted ? "submitted" :
                                    step.pending == State::Ready ? "ready" : "requested";
                std::cout << "HDR exact bloom=" << bloom << " capture=" << state << " pixels="
                          << after.after.width * after.after.height << " planes=3\n";
            }
        }
        if (dynamic) {
            // Recreate while an HDR copy of the previous extent is in flight.
            // Match against the original pixels once the round trip is complete.
            CHECK(capture.request(full));
            const auto originalId = draw();
            CHECK(capture.getState() == State::Submitted);
            const auto count = window.getSwapchain().getImages().size();
            beginSwapchainFrame(app, title, {2, 960, 540});
            const auto reduced = window.getSwapchain().getImages().size();
            changes += reduced != count;
            timings->recreated();
            CHECK(capture.getState() == State::Ready);
            const auto original = take(originalId, false);
            CHECK(capture.request(full));
            const auto small = present(true);
            CHECK(capture.getState() == State::Submitted);
            beginSwapchainFrame(app, title, {4, 1280, 720});
            changes += window.getSwapchain().getImages().size() != reduced;
            timings->recreated();
            CHECK(capture.getState() == State::Ready);
            take(small, false, 960, 540);
            CHECK(capture.request(full));
            checkIdenticalCaptures(original, take(present(true), false));
            std::cout << "HDR exact resize round trip planes=3\n";
        }
        timings->report();
        std::cout << "PASS " << (dynamic ? "Dynamic" : "Bloom") << " count changes=" << changes
                  << " with live Materials and ImGui\n";
        return changes ? 0 : 77;
    }

    if (option("--forward-image-count")) {
        const auto* context = ImGui::GetCurrentContext();
        const auto original = static_cast<VkSwapchainKHR>(window.getSwapchain());
        const auto count = window.getSwapchain().getImages().size();
        renderer.isBloomEnabled(true);
        for (size_t i = 0; i < count + 1; ++i) draw();
        CHECK(capture.request(full));
        const auto last = draw();
        CHECK(capture.getState() == State::Submitted);
        const bool changed = testForwardFrameCount(app);
        CHECK(ImGui::GetCurrentContext() == context);
        CHECK(static_cast<VkSwapchainKHR>(window.getSwapchain()) == original);
        CHECK(capture.getState() == State::Ready);
        const auto before = take(last, true);
        CHECK(capture.request(full));
        const auto resumed = draw();
        CHECK(resumed == last + 1);
        const auto after = take(resumed, true);
        checkIdenticalCaptures(before, after);
        renderer.isBloomEnabled(false);
        for (size_t i = 0; i < count + 1; ++i) draw(true);
        std::cout << "PASS Forward resumed with " << renderer.getRenderStats().frame.sceneDrawCalls
                  << " scene draws and ImGui, bloom on/off, "
                  << before.after.width * before.after.height << " identical pixels per plane\n";
        return changed ? 0 : 77;
    }
#endif

    for (bool bloom : {false, true}) {
        renderer.isBloomEnabled(bloom);
        draw();
        const auto plain = reference(renderer, window);
        CHECK(capture.getState() == State::Idle && capture.request(full));
        CHECK(capture.getState() == State::Requested && !capture.request());
        Capture::Frame empty;
        CHECK(!capture.tryTake(empty));
        const auto number = draw();
        CHECK(capture.getState() == State::Submitted && !capture.request());
        // Leave the result unread through several acquired images and fence resets.
        for (size_t i = 0; i <= window.getSwapchain().getImages().size(); ++i) {
            draw();
        }
        CHECK(capture.getState() == State::Ready && !capture.request());
        const auto clean = take(number, bloom);
        CHECK(clean.after.bytes == plain.bytes);
        checkFull(clean, true);
        CHECK(clean.before.bytes != clean.after.bytes);
        if (clean.before.format == VK_FORMAT_R8G8B8A8_UNORM || clean.before.format == VK_FORMAT_B8G8R8A8_UNORM) {
            size_t atLimit = 0;
            const auto& bytes = clean.before.bytes;
            for (size_t i = 0; i < bytes.size(); i += 4) {
                atLimit += bytes[i] == 255 || bytes[i + 1] == 255 || bytes[i + 2] == 255;
            }
            std::cout << "Input pixels with at least one RGB channel at 255: " << atLimit << '\n';
        }
        CHECK(capture.request(full));
        const auto marked = take(draw(true), bloom);
        checkFull(marked);
        CHECK(clean.before.bytes == marked.before.bytes && clean.after.bytes == marked.after.bytes);
        CHECK(clean.background.bytes == marked.background.bytes);
        // A subsequent pair must not inherit the third plane or its metadata.
        CHECK(capture.request());
        const auto pair = take(draw(), bloom);
        CHECK(pair.background.bytes.empty() && pair.background.format == VK_FORMAT_UNDEFINED);
        CHECK(pair.before.bytes == clean.before.bytes && pair.after.bytes == clean.after.bytes);
        std::cout << "PASS idle reference and ImGui exclusion, " << plain.width * plain.height << " pixels\n";
    }

    renderer.isBloomEnabled(false);
    if (textured) {
        Capture::Frame previous;
        auto camera = view.getCamera();
        materials::Orbit orbit;
        const auto pose = [&]() {
            using Space = lug::Graphics::Node::TransformSpace;
            camera->getParent()->setPosition(orbit.position(view.getViewport().getRatio()), Space::Parent);
            camera->lookAt({0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, Space::World);
        };
        pose();
        for (int i = 0; i < 5; ++i) {
            const auto plain = reference(renderer, window);
            CHECK(capture.request(full));
            const auto captured = draw();
            const auto azimuth = static_cast<int>(orbit.azimuth);
            // Render the next pose before polling the previous capture.
            orbit.advance(0.5f);
            pose();
            draw();
            auto current = take(captured, false);
            CHECK(current.after.bytes == plain.bytes);
            checkFull(current, true, azimuth);
            CHECK(current.before.bytes != previous.before.bytes && current.after.bytes != previous.after.bytes);
            previous = std::move(current);
        }
        std::cout << "PASS five orbit poses\n";
    }
#if defined(LUG_SYSTEM_WINDOWS)
    CHECK(capture.request(full));
    const auto old = draw();
    captureTest::resizeWindow(title, 960, 540);
    draw();
    CHECK(capture.getState() == State::Ready);
    checkFull(take(old, false));
    CHECK(capture.request(full));
    checkFull(take(draw(), false, 960, 540));
    captureTest::resizeWindow(title, 1280, 720);
    CHECK(capture.request(full));
    checkFull(take(draw(), false));
    std::cout << "PASS unread result across resize and return to 1280x720\n";
#endif
    CHECK(capture.request(full));
    draw();
    CHECK(capture.getState() == State::Submitted);
    return 0; // Exercise teardown before the last capture is consumed.
}

} // namespace

int main(int argc, char* argv[]) {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
#if defined(LUG_SYSTEM_WINDOWS)
        if (argc == 3 && (std::string(argv[1]) == "--endurance" || std::string(argv[1]) == "--endurance-quick")) {
            return testSwapchainEndurance(argv, false);
        }
#endif
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "Materials capture failed at " << error.what() << '\n';
        return 1;
    }
}
