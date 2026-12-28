#include "Application.hpp"
#include "CaptureWindow.hpp"
#include "MaterialsStress.hpp"

#include <imgui.h>
#include <lug/Graphics/ResourceManager.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace materials {
namespace {
namespace vk = lug::Graphics::Vulkan;
using lug::Graphics::FrameStatus;
using Memory = vk::API::DeviceMemory;
using Clock = std::chrono::steady_clock;
using AA = lug::Graphics::Renderer::Antialiasing;
constexpr char title[] = "Materials - window lifecycle";
constexpr unsigned cycles = 20;
const lug::System::Time dt{16667};

double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(std::string{"Materials window: "} + message);
}

double cpuMs() {
    FILETIME creation{}, exit{}, kernel{}, user{};
    check(GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user) != 0, "process times");
    const auto ticks = [](FILETIME t) { return (uint64_t{t.dwHighDateTime} << 32) | t.dwLowDateTime; };
    return static_cast<double>(ticks(kernel) + ticks(user)) / 10000.;
}

struct Trial {
    Application& app;
    vk::Renderer& renderer;
    vk::Render::Window& window;
    HWND handle;
    AA aa;
    std::ostream& out;

    void poll() {
        app.getInput().beginFrame();
        lug::Window::Event event;
        while (window.pollEvent(event)) {
            check(event.type != lug::Window::Event::Type::Close, "test window closed");
            app.onEvent(event);
        }
    }

    void draw(unsigned selection = 0) {
        poll();
        check(renderer.beginFrame(dt) == FrameStatus::Ready, "beginFrame");
        if (selection) {
            const auto subject = selection % 2 ? subjects[1 + (selection / 2) % 5] : Subject::Grid;
            app.setSubject(subject);
            check(app.setLighting(LightingSettings{rigs[selection % 4]}), "lighting preset");
            check(app.subject() == subject && app.rig().preset == rigs[selection % 4].preset, "selection");
            renderer.isBloomEnabled((selection % 4) < 2);
        }
        app.onFrame(dt);
        check(renderer.endFrame() == FrameStatus::Ready, "render or present");
        const auto& frame = renderer.getRenderStats().frame;
        check(renderer.getAntialiasing() == aa && !frame.skyBoxDrawCalls, "renderer configuration");
        check(frame.postProcessDrawCalls && (frame.postProcessDrawCalls > 1) == renderer.isBloomEnabled(), "bloom");
    }

    void verifySize(unsigned width, unsigned height) const {
        RECT client{};
        check(!IsIconic(handle) && GetClientRect(handle, &client), "no visible client");
        if (client.right != static_cast<LONG>(width) || client.bottom != static_cast<LONG>(height)) {
            std::cerr << "Requested " << width << "x" << height << ", got " << client.right << "x" << client.bottom << std::endl;
            throw std::runtime_error("client size");
        }
        const auto& extent = window.getSwapchain().getExtent();
        const auto& view = *window.getRenderViews().front();
        const auto& viewport = view.getViewport().extent;
        const auto& scissor = view.getScissor().extent;
        check(window.getWidth() == width && window.getHeight() == height &&
              extent.width == width && extent.height == height, "swapchain extent");
        check(viewport.width == width && viewport.height == height &&
              scissor.width == width && scissor.height == height, "viewport or scissor");
        const auto& proj = view.getCamera()->getProjectionMatrix();
        check(std::abs(std::abs(proj(1, 1) / proj(0, 0)) - float(width) / height) < 1.e-5f, "aspect ratio");
    }

    float distance() const {
        const auto camera = window.getRenderViews().front()->getCamera();
        const auto eye = app.rig().local(camera->getParent()->getAbsolutePosition());
        const auto center = camera->getViewMatrix() * lug::Math::Vec4f{0.f, 0.f, 0.f, 1.f};
        check(std::abs(eye.x()) < 1.e-4f && std::abs(eye.y()) < 1.e-4f && eye.z() > 0.f &&
              std::abs(center.x()) < 1.e-4f && std::abs(center.y()) < 1.e-4f, "off-center camera");
        return eye.z();
    }

    void verifyVisible() const {
        const auto& frame = renderer.getRenderStats().frame;
        check(frame.guiDrawCalls && frame.sceneDrawCalls == (app.subject() == Subject::Grid ? 49u : 1u), "visible draws");
        const auto aspect = window.getRenderViews().front()->getViewport().getRatio();
        const auto home = scene::eye(app.subject() != Subject::Grid, Orbit{}, aspect);
        check(std::abs(distance() - home.z()) < 1.e-4f, "home pose");
    }

    void verifyCameraResize() {
        app.setSubject(Subject::Iron);
        check(app.setLighting(LightingSettings{rigs[2]}), "rotated environment");
        const auto camera = window.getRenderViews().front()->getCamera();
        const auto resizeAndDraw = [&](bool portrait) {
            const unsigned width = portrait ? 540 : scene::width;
            const unsigned height = portrait ? 900 : scene::height;
            captureTest::resizeWindow(title, width, height);
            draw();
            verifySize(width, height);
        };

        Orbit orbit{37.f, -18.f, 4.5f, 30.f};
        for (bool automatic : {false, true}) {
            app.setOrbit(orbit, automatic);
            for (bool portrait : {true, false}) {
                resizeAndDraw(portrait);
                if (automatic) orbit.advance(dt.getSeconds<float>());
                const auto eye = app.rig().local(camera->getParent()->getAbsolutePosition());
                const auto expected = orbit.position(1.f) * (portrait ? 900.f / 540.f : 1.f);
                check(lug::Math::Vec3f{eye - expected}.length() < 1.e-4f, "orbit after resize");
                const auto center = camera->getViewMatrix() * lug::Math::Vec4f{0.f, 0.f, 0.f, 1.f};
                check(std::abs(center.x()) < 1.e-4f && std::abs(center.y()) < 1.e-4f, "orbit target");
            }
        }

        app.setOrbit(orbit, false);
        camera->getParent()->translate({0.3f, -0.2f, 0.f});
        camera->lookAt({0.1f, 0.2f, 0.f}, {0.f, 1.f, 0.f}, lug::Graphics::Node::TransformSpace::World);
        const auto freeView = camera->getViewMatrix();
        for (bool portrait : {true, false}) {
            resizeAndDraw(portrait);
            check(camera->getViewMatrix() == freeView, "free camera moved on resize");
        }
        std::cout << "PASS fixed orbit, automatic orbit and free camera across portrait and landscape\n";
    }

    void resize() {
        constexpr unsigned sizes[][2] = {{960, 540}, {1024, 768}, {720, 720}, {540, 900}, {1600, 900}, {1280, 720}};
        out << "step,width,height,first_present_ms,previous_subject,first_draws,eye_z,home_z,margin,tenth_draws,tenth_z,lighting,subject,"
               "bloom,draws,allocations,live,bytes,pools,sets,pipelines\n";
        unsigned n = 0, clipped = 0, offHome = 0, lateOffHome = 0, missingDraws = 0;
        Memory::Stats baseline{};
        for (unsigned round = 0; round < cycles; ++round) {
            // Omit one different non-reference size each round. End every group
            // at the same extent so retained memory can be compared directly.
            for (unsigned i = 0; i < 6; ++i) {
                if (i == round % 5) continue;
                ++n;
                const auto w = sizes[i][0], h = sizes[i][1];
                const auto previous = static_cast<VkSwapchainKHR>(window.getSwapchain());
                const auto start = Clock::now();
                captureTest::resizeWindow(title, w, h);
                draw();
                const auto ms = elapsed(start);
                verifySize(w, h);
                check(previous != static_cast<VkSwapchainKHR>(window.getSwapchain()), "swapchain not replaced");
                const auto subject = app.subject();
                const bool grid = subject == Subject::Grid;
                const auto draws = renderer.getRenderStats().frame.sceneDrawCalls;
                const float z = distance();
                const float home = scene::eye(!grid, Orbit{}, float(w) / h).z();
                // Signed clearance of the outer unit sphere to the tighter
                // frustum plane. Measure before setSubject() resets the camera.
                const auto& proj = window.getRenderViews().front()->getCamera()->getProjectionMatrix();
                const float slope = 1.f / std::max(std::abs(proj(0, 0)), std::abs(proj(1, 1)));
                const float edge = grid ? scene::spacing * (scene::gridSide / 2) : 0.f;
                const float margin = (z * slope - edge) / std::sqrt(1.f + slope * slope) - 1.f;
                if (margin < 0.f) ++clipped;
                if (std::abs(z - home) > 1.e-4f) ++offHome;

                // Keep the subject and lighting unchanged across several swapchain rotations.
                for (unsigned j = 1; j < 10; ++j) draw();
                const auto lateDraws = renderer.getRenderStats().frame.sceneDrawCalls;
                const float lateZ = distance();
                if (std::abs(lateZ - home) > 1.e-4f) ++lateOffHome;
                const auto expected = grid ? 49u : 1u;
                if (draws != expected || lateDraws != expected) ++missingDraws;

                draw(n);
                verifyVisible();
                const auto mem = Memory::getStats();
                const auto& stats = renderer.getRenderStats();
                const auto counts = renderer.getResourceManager()->getStats();
                out << n << ',' << w << ',' << h << ',' << ms << ',' << key(subject) << ',' << draws << ','
                    << z << ',' << home << ',' << margin << ',' << lateDraws << ',' << lateZ << ','
                    << app.rig().key << ',' << key(app.subject()) << ','
                    << renderer.isBloomEnabled() << ',' << stats.frame.sceneDrawCalls << ',' << mem.allocations << ','
                    << mem.live << ',' << mem.bytes << ',' << stats.resources.descriptorPools << ','
                    << stats.resources.descriptorSets << ',' << counts.pipelines << std::endl;
                check(counts.materials == 61 && counts.skyBoxes == 6, "scene resources");
                if (n == 50) baseline = mem;
                if (i == 5 && n > 50) {
                    check(mem.bytes == baseline.bytes && mem.live == baseline.live, "memory drift at 1280x720");
                }
            }
        }
        std::cout << "Resize count=" << n << " first frame off home=" << offHome << " clipped=" << clipped
                  << " tenth frame off home=" << lateOffHome << " incomplete draws=" << missingDraws << std::endl;
        check(n == 100, "resize count");
        // Report all sizes before failing so the CSV includes the reverse transition.
        check(!clipped && !offHome && !lateOffHome && !missingDraws, "framing after resize");
        verifyCameraResize();
    }

    // GPU queries arrive several frames late. Reject samples from the previous
    // phase, including those still in flight at the time of minimization.
    void measure(unsigned cycle, bool hidden, bool pause) {
        const auto first = renderer.getRenderStats().frame.frameNumber;
        const double cpuStart = cpuMs();
        const auto start = Clock::now();
        uint64_t samples = 0;
        double gpuMs = 0.;
        do {
            check((IsIconic(handle) != FALSE) == hidden, "unexpected window state");
            if (hidden) {
                poll();
                check(window.isMinimized(), "minimization not reported");
                if (!pause) {
                    // A deferred begin must not be paired with an endFrame.
                    check(renderer.beginFrame({}) == FrameStatus::Deferred, "expected deferred frame");
                }
                check(MsgWaitForMultipleObjectsEx(0, nullptr, 20, QS_ALLINPUT, MWMO_INPUTAVAILABLE) != WAIT_FAILED,
                      "message wait");
                continue;
            }
            draw();
            const auto& gpu = renderer.getRenderStats().frame.gpu;
            if (gpu.frameNumber > first && gpu.viewCount == 1) {
                ++samples;
                gpuMs += gpu.viewMs;
            }
        } while (elapsed(start) < 500.);
        const auto wall = elapsed(start);
        const auto cpu = cpuMs() - cpuStart;
        const auto frames = renderer.getRenderStats().frame.frameNumber - first;
        const auto mem = Memory::getStats();
        out << cycle << ',' << (hidden ? "minimized" : "visible") << ',' << app.rig().key << ',' << key(app.subject())
            << ',' << renderer.isBloomEnabled() << ',' << window.getWidth() << ',' << window.getHeight()
            << ',' << wall << ',' << cpu << ',' << frames << ',' << samples << ',';
        if (samples) out << gpuMs;
        out << ',' << mem.live << ',' << mem.bytes << ",," << std::endl;
        if (hidden) check(!frames && !samples, "unexpected submission while minimized");
        else check(frames > 0, "no frames");
        check(wall < 5000., "slow presentation");
    }

    void minimize(bool pause) {
        out << "cycle,phase,lighting,subject,bloom,width,height,wall_ms,cpu_ms,frames,gpu_samples,gpu_view_ms,"
               "live,bytes,restore_ms,swapchain_replaced\n";
        for (unsigned i = 1; i <= cycles; ++i) {
            draw(i);
            verifyVisible();
            const auto pose = window.getRenderViews().front()->getCamera()->getViewMatrix();
            const auto previous = static_cast<VkSwapchainKHR>(window.getSwapchain());
            measure(i, false, pause);
            const auto before = Memory::getStats();
            const auto subject = app.subject();
            const auto preset = app.rig().preset;
            const auto bloom = renderer.isBloomEnabled();
            std::cout << "Minimize cycle " << i << " / " << cycles << std::endl;
            ShowWindow(handle, SW_SHOWMINNOACTIVE);
            check(IsIconic(handle) != FALSE, "not minimized");
            RECT client{};
            check(GetClientRect(handle, &client) != 0, "minimized client");
            std::cout << "Iconic client=" << client.right << 'x' << client.bottom
                      << " window=" << window.getWidth() << 'x' << window.getHeight() << " pause=" << pause << std::endl;
            measure(i, true, pause);
            const auto start = Clock::now();
            ShowWindow(handle, SW_SHOWNOACTIVATE);
            draw();
            const auto ms = elapsed(start);
            verifySize(scene::width, scene::height);
            verifyVisible();
            check(app.subject() == subject && app.rig().preset == preset && renderer.isBloomEnabled() == bloom,
                  "selection changed on restore");
            check(window.getRenderViews().front()->getCamera()->getViewMatrix() == pose, "camera jump");
            check(ms < 5000., "slow restore");
            const auto mem = Memory::getStats();
            out << i << ",restored," << app.rig().key << ',' << key(app.subject()) << ',' << renderer.isBloomEnabled()
                << ',' << window.getWidth() << ',' << window.getHeight() << ",,,1,,," << mem.live << ',' << mem.bytes
                << ',' << ms << ',' << (previous != static_cast<VkSwapchainKHR>(window.getSwapchain())) << std::endl;
            check(mem.live == before.live && mem.bytes == before.bytes, "memory changed on restore");
        }
    }
};

void campaign(bool msaa, WindowTest test, std::ostream& out) {
    // Work in physical pixels only for the test window. DPI virtualization
    // can otherwise clamp a 900-pixel client to the logical desktop height.
    const int logicalHeight = GetSystemMetrics(SM_CYSCREEN);
    if (test == WindowTest::Resize) {
        check(SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) != nullptr, "test DPI context");
    }
    std::cout << "Desktop height before test=" << logicalHeight << " test desktop=" << GetSystemMetrics(SM_CXSCREEN)
              << "x" << GetSystemMetrics(SM_CYSCREEN) << std::endl;
    Application app;
    const auto aa = msaa ? AA::MSAA4X : AA::NoAA;
    app.getGraphicsInfo().rendererInitInfo.antialiasing = aa;
    app.getRenderWindowInfo().windowInitInfo.title = title;
    char name[] = "materials";
    char* args[]{name, nullptr};
    check(app.init(1, args), "initialization");
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
    ImGui::GetIO().IniFilename = nullptr;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = static_cast<vk::Render::Window&>(*app.getWindow());
    Trial trial{app, renderer, window, captureTest::findWindow(title), aa, out};
    std::cout << "Window test on " << renderer.getPhysicalDeviceInfo()->properties.deviceName
              << " MSAA=" << (msaa ? 4 : 1) << std::endl;
    trial.draw();
    // Load both panoramas and the pipelines before starting the measurements.
    for (unsigned i = 1; i <= 20; ++i) trial.draw(i);
    trial.verifySize(scene::width, scene::height);
    trial.verifyVisible();
    if (test == WindowTest::Resize) trial.resize();
    else trial.minimize(test == WindowTest::MinimizePaused);
}
} // namespace

void runWindowStress(bool msaa, WindowTest test, const std::string& exportDirectory) {
    const std::string name = test == WindowTest::Resize ? "materials-resize" :
                             test == WindowTest::MinimizePaused ? "materials-minimize-paused" : "materials-minimize";
    std::ofstream csv;
    if (!exportDirectory.empty()) {
        csv.open(exportDirectory + "/" + name + (msaa ? "-4x.csv" : "-1x.csv"));
        check(csv.is_open(), "CSV open");
    }
    const auto before = Memory::getStats();
    try {
        campaign(msaa, test, csv.is_open() ? csv : std::cout);
    } catch (...) {
        const auto after = Memory::getStats();
        std::cerr << "After teardown on failure live=" << after.live << " bytes=" << after.bytes << std::endl;
        throw;
    }
    const auto after = Memory::getStats();
    if (csv.is_open()) {
        csv.close();
        check(csv.good(), "CSV close");
    }
    std::cout << "After teardown live=" << after.live << " bytes=" << after.bytes << std::endl;
    check(after.live == before.live && after.bytes == before.bytes, "Vulkan memory after teardown");
}
} // namespace materials
