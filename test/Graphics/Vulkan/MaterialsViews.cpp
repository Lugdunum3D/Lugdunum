#include "Application.hpp"
#include "SwapchainFrameTest.hpp"

#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <imgui.h>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Vulkan/API/Queue.hpp>
#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(std::to_string(__LINE__) + " " #condition); } while (false)

// Two sequential full-frame views of the same scene. Read each view's output
// before the following view or ImGui can overwrite the presentation image.
int testMaterialsViews(Application& app, const char* title, bool msaa) {
    namespace vk = lug::Graphics::Vulkan;
    using Capture = vk::Render::ToneMappingCapture;
    using lug::Graphics::FrameStatus;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = *renderer.getRenderWindow();
    auto& first = static_cast<vk::Render::View&>(*window.getRenderViews().front());
    auto& scene = first.getCamera()->getParent()->getScene();
    lug::Graphics::Builder::Camera builder(renderer);
    builder.setFovY(materials::scene::fovY);
    builder.setZNear(materials::scene::nearPlane);
    builder.setZFar(100.f);
    auto camera = builder.build();
    auto* node = scene.createSceneNode("second camera");
    CHECK(node && camera);
    scene.getRoot().attachChild(*node);
    node->attachCamera(camera);
    node->setPosition({2.f, 0.f, 32.f});
    camera->lookAt({0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, lug::Graphics::Node::TransformSpace::World);
    auto info = first.getInfo();
    info.camera = camera;
    auto* second = static_cast<vk::Render::View*>(window.createView(info));
    CHECK(second && window.getRenderViews().size() == 2);
    CHECK(first.getCamera()->getViewMatrix() != camera->getViewMatrix());
    const std::array<Capture*, 2> captures{{first.getRenderTechnique()->getToneMappingCapture(),
                                          second->getRenderTechnique()->getToneMappingCapture()}};
    const auto family = renderer.getDevice().getQueue("queue_graphics")->getQueueFamily()->getIdx();
    CHECK(captures[0] && captures[1] && captures[0] != captures[1]);
    if (!captures[0]->isSupported() || !captures[1]->isSupported() ||
        !renderer.getPhysicalDeviceInfo()->queueFamilies[family].timestampValidBits) return 77;

    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
    const lug::System::Time elapsed{16667};
    const auto& chain = window.getSwapchain();
    std::array<Capture::Frame, 2> reference;
    unsigned changes = 0, samples = 0;
    for (bool bloom : {false, true}) {
        renderer.isBloomEnabled(bloom);
        for (uint32_t minimum : {0u, 3u, 2u, 3u, 4u, 2u, 4u, 3u}) {
            const auto before = chain.getImages().size();
            const auto start = renderer.getRenderStats().frame.frameNumber;
            const auto previousSamples = samples;
            std::vector<uint64_t> history;
            for (size_t i = 0; i < chain.getImages().size() + 4; ++i) {
                app.getInput().beginFrame();
                lug::Window::Event event;
                while (window.pollEvent(event)) CHECK(event.type != lug::Window::Event::Type::Close);
                if (!i && minimum) {
                    beginSwapchainFrame(app, title, {minimum});
                    changes += chain.getImages().size() != before;
                } else {
                    CHECK(renderer.beginFrame(elapsed) == FrameStatus::Ready);
                }
                if (!i) {
                    history.resize(chain.getImages().size());
                    for (auto* capture : captures) CHECK(capture->request());
                }
                const auto image = static_cast<size_t>(&window.getCurrentImage() - chain.getImages().data());
                app.onFrame(elapsed);
                CHECK(renderer.endFrame() == FrameStatus::Ready);
                const auto& stats = renderer.getRenderStats().frame;
                CHECK(stats.frameNumber == start + i + 1 && stats.sceneDrawCalls == 98 && stats.guiDrawCalls);
                // The second baseline follows a live frame without a recreation.
                if (minimum) {
                    CHECK(stats.gpu.frameNumber == history.at(image));
                    CHECK(stats.gpu.viewCount == (history.at(image) ? 2u : 0u));
                    if (stats.gpu.frameNumber) {
                        CHECK(stats.gpu.resolvePasses == (msaa ? 2u : 0u));
                        CHECK(stats.gpu.bloomPasses == (bloom ? 2u : 0u));
                        ++samples;
                    }
                }
                history.at(image) = i ? stats.frameNumber : 0;
            }
            if (minimum) CHECK(samples > previousSamples);
            for (size_t i = 0; i < captures.size(); ++i) {
                Capture::Frame pixels;
                CHECK(captures[i]->tryTake(pixels) && pixels.frameNumber == start + 1);
                CHECK(pixels.bloomEnabled == bloom && !pixels.before.bytes.empty() && !pixels.after.bytes.empty());
                if (!minimum) {
                    reference[i] = std::move(pixels);
                } else {
                    CHECK(reference[i].before.bytes == pixels.before.bytes && reference[i].after.bytes == pixels.after.bytes);
                }
            }
            CHECK(reference[0].before.bytes != reference[1].before.bytes);
            CHECK(reference[0].after.bytes != reference[1].after.bytes);
            if (minimum) std::cout << "Views exact bloom=" << bloom << " planes=4\n";
        }
    }
    std::cout << "PASS two active views changes=" << changes << " draws=98 pairedSamples=" << samples << '\n';
    return changes ? 0 : 77;
}
