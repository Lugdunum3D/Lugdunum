#include "Application.hpp"
#include "AllocationProbe.hpp"
#include "SwapchainFrameTest.hpp"
#include "MotionProbe.hpp"
#include "MaterialsCaptureReport.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <imgui.h>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Render/Camera/Camera.hpp>
#include <lug/Graphics/Scene/Scene.hpp>
#include <lug/Graphics/Vulkan/Render/Technique/Forward.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(std::to_string(__LINE__) + " " #condition); } while (false)

struct ForwardFrameTest {
    using Forward = Technique::Forward;

    static void setScale(Renderer& renderer, View& view, double scale) {
        auto& forward = static_cast<Forward&>(*view.getRenderTechnique());
        CHECK(renderer.getDevice().waitIdle());
        CHECK(forward.configureResolution(renderer.getRenderWindow()->getSwapchain().getImagesViews(), scale));
    }

    static void rejectScaledMsaa(Renderer& renderer, View& view) {
        auto& forward = static_cast<Forward&>(*view.getRenderTechnique());
        CHECK(renderer.getDevice().waitIdle());
        CHECK(!forward.configureResolution(renderer.getRenderWindow()->getSwapchain().getImagesViews(), 0.5));
        CHECK(!forward._resolution.isScaled());
    }

    static void rejectTinyInput(Renderer& renderer, View& view) {
        auto& forward = static_cast<Forward&>(*view.getRenderTechnique());
        const auto& chain = renderer.getRenderWindow()->getSwapchain();
        CHECK(renderer.getDevice().waitIdle());
        const auto previous = forward._upscaler.get();
        CHECK(previous && !forward.configureResolution(chain.getImagesViews(), 1.0 / 720.0));
        CHECK(forward._upscaler.get() == previous && forward._resolution.renderExtent.height == 480);
    }

    static size_t descriptors(const Forward& forward) {
        std::set<const DescriptorSetCache::DescriptorSet*> sets;
        for (const auto& frame : forward._framesData) {
            sets.insert(frame.cameraDescriptorSet);
            sets.insert(frame.skyBoxDescriptorSet);
            sets.insert(frame.lightDescriptorSet);
            for (const auto* group : {&frame.materialDescriptorSets, &frame.materialTexturesDescriptorSets}) {
                sets.insert(group->begin(), group->end());
            }
        }
        sets.erase(nullptr);
        return sets.size();
    }

    static VkDeviceSize inspect(const Forward& forward, const API::Swapchain& chain) {
        CHECK(forward._framesData.size() == chain.getImages().size());
        const auto& resolution = forward._resolution;
        CHECK(resolution.displayArea.extent.width == chain.getExtent().width && resolution.displayArea.extent.height == chain.getExtent().height);
        const auto extent = resolution.renderExtent;
        const auto& targets = forward._renderer.getRenderWindow()->getForwardTargets();
        CHECK(targets.presentation == chain.getFormat().format);
        std::set<VkImage> images;
        std::set<VkCommandBuffer> commands;
        std::set<VkSemaphore> semaphores;
        std::set<VkDeviceMemory> allocations;
        VkDeviceSize total = 0;
        for (size_t i = 0; i < forward._framesData.size(); ++i) {
            const auto& frame = forward._framesData[i];
            const auto& fb = frame.framebuffer;
            CHECK(fb.swapchainImageView == &chain.getImagesViews()[i]);
            CHECK(fb.swapchainImageView->getImage() == &chain.getImages()[i]);
            CHECK(static_cast<VkFramebuffer>(fb.framebuffer));
            CHECK(fb.framebuffer.getExtent().width == extent.width && fb.framebuffer.getExtent().height == extent.height);
            CHECK(frame.renderCmdBuffer.getCommandPool() == &forward._graphicsCommandPool);
            CHECK(frame.transferCmdBuffer.getCommandPool() == &forward._transferCommandPool);
            for (const auto* cmd : {&frame.renderCmdBuffer, &frame.transferCmdBuffer}) {
                CHECK(static_cast<VkCommandBuffer>(*cmd) && commands.insert(static_cast<VkCommandBuffer>(*cmd)).second);
            }
            CHECK(frame.renderFence.getStatus() == VK_SUCCESS && frame.transferFence.getStatus() == VK_SUCCESS);
            for (const auto* signal : {&frame.transferSemaphore, &frame.drawPassCompleteSemaphore}) {
                CHECK(static_cast<VkSemaphore>(*signal) && semaphores.insert(static_cast<VkSemaphore>(*signal)).second);
            }
            const auto memory = static_cast<VkDeviceMemory>(fb.memory);
            CHECK(memory && allocations.insert(memory).second);
            total += fb.memory.getSize();
            const auto samples = fb.antialiasing == Renderer::Antialiasing::NoAA ? VK_SAMPLE_COUNT_1_BIT : VK_SAMPLE_COUNT_4_BIT;
            const bool local = resolution.isScaled() || samples != VK_SAMPLE_COUNT_1_BIT;
            CHECK(forward.backgroundView(frame) == (local ? &fb.skyboxImage.imageView : fb.swapchainImageView));
            const auto depthUsage = resolution.isScaled() ? ForwardTargets::sampledDepthUsage : ForwardTargets::depthUsage;
            CHECK(fb.skyboxImage.image.getFormat() == targets.presentation);
            CHECK(fb.sampledSkyboxImage.image.getFormat() == targets.presentation);
            CHECK(fb.sceneImage.image.getFormat() == targets.scene);
            CHECK(fb.sampledSceneImage.image.getFormat() == targets.scene);
            CHECK(fb.glowImage.image.getFormat() == targets.bloom);
            CHECK(fb.sampledGlowImage.image.getFormat() == targets.bloom);
            CHECK(fb.depthBuffer.image.getFormat() == targets.depth);
            for (const auto* attachment : {&fb.skyboxImage, &fb.sceneImage, &fb.glowImage, &fb.depthBuffer,
                                           &fb.sampledSkyboxImage, &fb.sampledSceneImage, &fb.sampledGlowImage}) {
                const auto& image = attachment->image;
                const bool resolved = attachment == &fb.sampledSkyboxImage || attachment == &fb.sampledSceneImage ||
                                      attachment == &fb.sampledGlowImage;
                CHECK(image.getSampleCount() == (resolved ? VK_SAMPLE_COUNT_1_BIT : samples));
                CHECK(image.getUsage() == (attachment == &fb.depthBuffer ? depthUsage : ForwardTargets::colorUsage));
                CHECK(static_cast<VkImage>(image) && images.insert(static_cast<VkImage>(image)).second);
                CHECK(static_cast<VkImageView>(attachment->imageView) && attachment->imageView.getImage() == &image);
                CHECK(image.getDeviceMemory() == &fb.memory);
                CHECK(image.getDeviceMemoryOffset() + image.getRequirements().size <= fb.memory.getSize());
                CHECK(image.getExtent().width == extent.width && image.getExtent().height == extent.height);
            }
        }
        return total;
    }

    static void checkResolution(Renderer& renderer, Forward& forward, const std::function<void()>& draw) {
        const auto& chain = renderer.getRenderWindow()->getSwapchain();
        const auto handle = static_cast<VkSwapchainKHR>(chain);
        const auto camera = forward._renderView.getCamera();
        const auto projection = camera->getProjectionMatrix();
        CHECK(renderer.getDevice().waitIdle());
        const auto nativeBytes = inspect(forward, chain);
        CHECK(chain.getExtent().width == 1280 && chain.getExtent().height == 720);
        CHECK(forward.configureResolution(chain.getImagesViews(), 2.0 / 3.0));
        CHECK(forward._resolution.renderExtent.width == 853 && forward._resolution.renderExtent.height == 480);
        const auto reducedBytes = inspect(forward, chain);
        CHECK(reducedBytes < nativeBytes);
        {
            AllocationProbe calls;
            CHECK(forward.configureResolution(chain.getImagesViews(), 2.0 / 3.0));
            CHECK(!calls.created && !calls.destroyed && !calls.allocated && !calls.freed);
        }

        // Exercise Forward+ rather than the short light list used by Materials.
        ::lug::Graphics::Builder::Light builder{renderer};
        builder.setType(::lug::Graphics::Render::Light::Type::Point);
        builder.setDistance(0.5f);
        builder.setConstantAttenuation(1.f);
        auto light = builder.build();
        CHECK(light);
        auto& scene = camera->getParent()->getScene();
        for (unsigned i = 0; i < 33; ++i) {
            auto* node = scene.createSceneNode("local" + std::to_string(i));
            CHECK(node);
            scene.getRoot().attachChild(*node);
            node->attachLight(light);
        }
        const auto& grid = forward._lightGrid.header;
        for (bool bloom : {false, true}) {
            renderer.isBloomEnabled(bloom);
            for (size_t i = 0; i <= chain.getImages().size(); ++i) draw();
            CHECK(bool(forward._bloomPass) == bloom);
            CHECK(grid.words && grid.columns == 14 && grid.rows == 8);
            CHECK(grid.originX == 0.f && grid.originY == 0.f);
        }
        CHECK(renderer.getDevice().waitIdle());
        CHECK(camera->getProjectionMatrix() == projection);
        CHECK(forward.configureResolution(chain.getImagesViews(), 1.0));
        CHECK(!forward._resolution.isScaled() && inspect(forward, chain) == nativeBytes);
        CHECK(handle == static_cast<VkSwapchainKHR>(renderer.getRenderWindow()->getSwapchain()));
        draw();
        CHECK(grid.words && grid.columns == 20 && grid.rows == 12);
        std::cout << "PASS Forward 1280x720 -> 853x480 -> 1280x720, tiles 14x8 -> 20x12, bloom off/on, attachment bytes "
                  << nativeBytes << " -> " << reducedBytes << " -> " << nativeBytes << '\n';
    }

    static bool run(Application& app, Renderer& renderer, Forward& forward) {
        CHECK(renderer.getDevice().waitIdle());
        const auto& original = renderer.getRenderWindow()->getSwapchain();
        const auto graphics = static_cast<VkCommandPool>(forward._graphicsCommandPool);
        const auto transfer = static_cast<VkCommandPool>(forward._transferCommandPool);
        CHECK(graphics && transfer && descriptors(forward) > 0);
        CHECK(!forward.rebuildFrameResources({}, false));
        inspect(forward, original);
        const auto& fb = forward._framesData.front().framebuffer;
        std::cout << "Forward per slot color=" << fb.sceneImage.image.getRequirements().size
                  << " depth=" << fb.depthBuffer.image.getRequirements().size
                  << " sampled=" << fb.sampledSceneImage.image.getRequirements().size
                  << " allocation=" << fb.memory.getSize() << '\n';

        // Isolate Forward's allocations while borrowing images from a second window.
        CHECK(!forward.onSwapchainRecreated({}));
        CHECK(forward.releasePostProcess(true));
        const auto& allocator = renderer.getDescriptorSetAllocator();
        const bool changed = testSwapchainFrameCount(app, [&](const API::Swapchain& chain) {
            const auto before = forward._framesData.size();
            const auto count = chain.getImages().size();
            const bool resize = before != count;
            CHECK(chain.getFormat().format == original.getFormat().format);
            size_t lightAllocations = 0;
            for (const auto& frame : forward._framesData) lightAllocations += frame.lights != nullptr;
            const auto borrowed = descriptors(forward);
            const auto live = allocator.getStats().descriptorSets;
            AllocationProbe calls;
            CHECK(forward.rebuildFrameResources(chain.getImagesViews(), false));
            const auto bytes = inspect(forward, chain);
            CHECK(graphics == static_cast<VkCommandPool>(forward._graphicsCommandPool));
            CHECK(transfer == static_cast<VkCommandPool>(forward._transferCommandPool));
            CHECK(!calls.overlap && calls.created == (resize ? count * 7 : 0));
            CHECK(calls.destroyed == (resize ? before * 7 : 0));
            CHECK(calls.allocated == (resize ? count : 0) && calls.freed == (resize ? before + lightAllocations : 0));
            CHECK(calls.bytes == (resize ? bytes : 0));
            CHECK(descriptors(forward) == (resize ? 0 : borrowed));
            if (resize) {
                for (const auto& frame : forward._framesData) {
                    CHECK(!frame.cameraBuffer && !frame.bloomBuffer && !frame.lights);
                    CHECK(!frame.shadowBuffer && frame.materialBuffers.empty());
                }
            }
            CHECK(live == allocator.getStats().descriptorSets + (resize ? borrowed : 0));
            std::cout << "Forward " << before << "->" << count << " images=" << calls.created
                      << " destroyed=" << calls.destroyed << " alloc=" << calls.allocated << " freed=" << calls.freed
                      << " bytes=" << bytes << " setsReleased=" << (resize ? borrowed : 0) << '\n';
        });
        inspect(forward, original);
        CHECK(forward.rebuildPostProcess(true));
        return changed;
    }
};

} // Render
} // Vulkan
} // Graphics
} // lug

bool testForwardFrameCount(Application& app) {
    namespace vk = lug::Graphics::Vulkan;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& view = static_cast<vk::Render::View&>(*app.getWindow()->getRenderViews().front());
    auto& forward = static_cast<vk::Render::Technique::Forward&>(*view.getRenderTechnique());
    return vk::Render::ForwardFrameTest::run(app, renderer, forward);
}

void testTinyTemporalInput(Application& app) {
    namespace vk = lug::Graphics::Vulkan;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& view = static_cast<vk::Render::View&>(*app.getWindow()->getRenderViews().front());
    vk::Render::ForwardFrameTest::rejectTinyInput(renderer, view);
}

void testJitter(Application& app, const std::function<void()>& draw) {
    namespace vk = lug::Graphics::Vulkan;
    using Probe = vk::Render::MotionProbe;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& view = static_cast<vk::Render::View&>(*app.getWindow()->getRenderViews().front());
    const auto projection = view.getCamera()->getProjectionMatrix();

    // Measure actual subpixel displacement using the symmetric grid silhouette.
    // Cleared pixels form the background. No tone mapping or lighting threshold.
    const auto inspect = [&](unsigned phase, unsigned count) {
        const auto jitter = Probe::jitter(view);
        CHECK(jitter.count == count && jitter.phase == phase);
        CHECK(view.getCamera()->getProjectionMatrix() == projection);
        const auto scene = Probe::read(renderer, view, true);
        const auto motion = Probe::read(renderer, view);
        CHECK(scene.width == motion.width && scene.height == motion.height);
        double sumX = 0, sumY = 0;
        unsigned covered = 0;
        for (uint32_t y = 0; y < scene.height; ++y) {
            for (uint32_t x = 0; x < scene.width; ++x) {
                std::array<float, 4> velocity{};
                CHECK(motion.rgba(x, y, velocity));
                CHECK(std::abs(velocity[0] * scene.width) < .002f && std::abs(velocity[1] * scene.height) < .002f);
                if (std::memcmp(scene.bytes.data(), scene.bytes.data() + 8 * (x + y * scene.width), 8) != 0) {
                    ++covered;
                    sumX += x + .5;
                    sumY += y + .5;
                }
            }
        }
        CHECK(covered > scene.width * scene.height / 10);
        const double dx = sumX / covered - .5 * scene.width, dy = sumY / covered - .5 * scene.height;
        std::cout << "Jitter " << phase << "/" << count << " px " << dx << "," << dy
                  << " expected " << jitter.x << "," << jitter.y << '\n';
        CHECK(std::abs(dx - jitter.x) < .25 && std::abs(dy - jitter.y) < .25);
    };

    inspect(0, 8);
    for (unsigned frame = 1; frame <= 8; ++frame) {
        draw();
        inspect(frame % 8, 8);
    }
    vk::Render::ForwardFrameTest::setScale(renderer, view, 2.0 / 3.0);
    for (unsigned frame = 0; frame < 18; ++frame) {
        draw();
        inspect(frame, 18);
    }
    view.resetTemporalHistory();
    draw();
    inspect(0, 18);
}

void testMotion(Application& app, const std::function<void()>& draw, const std::string& directory) {
    namespace vk = lug::Graphics::Vulkan;
    using Test = vk::Render::ForwardFrameTest;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& view = static_cast<vk::Render::View&>(*app.getWindow()->getRenderViews().front());
    auto camera = view.getCamera();
    auto* eye = camera->getParent();
    auto* sphere = eye->getScene().getSceneNode("sphere24");
    CHECK(sphere && renderer.hasMotionVectors());
    using AA = lug::Graphics::Renderer::Antialiasing;
    renderer.setAntialiasing(AA::MSAA4X);
    CHECK(renderer.getAntialiasing() == AA::NoAA);
    renderer.isBloomEnabled(true);
    CHECK(!renderer.isBloomEnabled());
    const auto projection = camera->getProjectionMatrix();
    const auto transform = projection * camera->getViewMatrix();
    const auto delta = app.rig().world({0.18f, 0.09f, 0.f});
    const auto center = transform * lug::Math::Vec4f{0.f, 0.f, 0.f, 1.f};
    const auto moved = transform * lug::Math::Vec4f{delta.x(), delta.y(), delta.z(), 1.f};
    // Project the object centre independently. Surface depths differ by up to a sphere radius.
    const float x = 0.5f * (center.x() / center.w() - moved.x() / moved.w());
    const float y = 0.5f * (moved.y() / moved.w() - center.y() / center.w());
    CHECK(x < -0.001f && y > 0.001f);
    const auto probe = [&](const char* name, float factor, bool stationary) {
        const auto image = vk::Render::MotionProbe::read(renderer, view);
        CHECK(image.width && image.height && camera->getProjectionMatrix() == projection);
        std::array<float, 4> pixel{};
        CHECK(image.rgba(image.width / 2, image.height / 2, pixel));
        std::cout << "Motion " << name << " " << image.width << 'x' << image.height << " px "
                  << pixel[0] * image.width << "," << pixel[1] * image.height << " expected "
                  << x * factor * image.width << "," << y * factor * image.height << '\n';
        CHECK(std::abs(pixel[0] - x * factor) < std::abs(x * factor) * .08f + .002f / image.width);
        CHECK(std::abs(pixel[1] - y * factor) < std::abs(y * factor) * .08f + .002f / image.height);
        if (stationary) {
            for (uint32_t row = 0; row < image.height; ++row) {
                for (uint32_t col = 0; col < image.width; ++col) {
                    CHECK(image.rgba(col, row, pixel));
                    CHECK(std::abs(pixel[0] * image.width) < .002f && std::abs(pixel[1] * image.height) < .002f);
                }
            }
        }
        if (!directory.empty()) {
            std::ofstream file(directory + "/" + name + ".rg16f", std::ios::binary);
            file.write(reinterpret_cast<const char*>(image.bytes.data()), image.bytes.size());
            CHECK(file.good());
        }
    };

    using Space = lug::Graphics::Node::TransformSpace;
    probe("first", 0, true);
    draw();
    probe("static", 0, true);
    sphere->translate(delta, Space::World);
    draw();
    probe("object", 1, false);
    eye->translate(delta, Space::World);
    draw();
    probe("camera", -1, false);
    draw();
    probe("stopped", 0, true);
    eye->translate(delta, Space::World);
    view.resetTemporalHistory();
    draw();
    probe("cut", 0, true);
    Test::setScale(renderer, view, 2.0 / 3.0);
    draw();
    probe("resized", 0, true);
    eye->translate(-delta, Space::World);
    draw();
    probe("reduced", 1, false);
    const auto outside = app.rig().world({120.f, 0.f, 0.f});
    sphere->translate(outside, Space::World);
    draw();
    CHECK(renderer.getRenderStats().frame.sceneDrawCalls == 48);
    sphere->translate(-outside, Space::World);
    draw();
    CHECK(renderer.getRenderStats().frame.sceneDrawCalls == 49);
    const auto image = vk::Render::MotionProbe::read(renderer, view);
    std::array<float, 4> pixel{};
    CHECK(image.rgba(image.width / 2, image.height / 2, pixel));
    CHECK(pixel[0] > .99f);
    std::cout << "Motion on re-entry from the right: " << pixel[0] << " UV\n";
    std::cout << "PASS motion in previous minus current UV, rigid instance, camera, cut and resize\n";
}

void testForwardResolution(Application& app, const std::function<void()>& draw) {
    namespace vk = lug::Graphics::Vulkan;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& view = static_cast<vk::Render::View&>(*app.getWindow()->getRenderViews().front());
    auto& forward = static_cast<vk::Render::Technique::Forward&>(*view.getRenderTechnique());
    vk::Render::ForwardFrameTest::checkResolution(renderer, forward, draw);
}

static void checkToneMapping(const lug::Graphics::Vulkan::Render::ToneMappingCapture::Frame& frame,
                             const VkPhysicalDeviceProperties& gpu, const std::string& directory) {
    const auto& src = frame.before;
    const auto area = frame.displayArea;
    const auto dst = area.extent;
    const auto subTexelBits = gpu.limits.subTexelPrecisionBits;
    const auto result = materials::capture::analyze(frame, subTexelBits);
    const auto& errors = result.errors;
    const auto total = result.sumAbsoluteError;
    const size_t count = size_t(dst.width) * dst.height * 3;
    const auto percentile = [&](double fraction) {
        size_t cumulative = 0;
        for (size_t i = 0; i < errors.size(); ++i) {
            cumulative += errors[i];
            if (double(cumulative) >= fraction * double(count)) return i;
        }
        return errors.size();
    };
    std::cout << "HDR reference src=" << src.width << 'x' << src.height << " dst=" << dst.width << 'x' << dst.height
              << " origin=" << area.offset.x << ',' << area.offset.y << " bloom=" << frame.bloomEnabled
              << " background=" << !frame.background.bytes.empty() << " channels=" << count << " sum=" << total
              << " mean=" << double(total) / double(count) << " p95=" << percentile(.95) << " p99=" << percentile(.99)
              << " p999=" << percentile(.999) << " max=" << result.maxError << " over1=" << count - errors[0] - errors[1]
              << " bits=" << subTexelBits << " outside=" << result.outsideChannels
              << " worst=" << result.worstX << ',' << result.worstY << ',' << "RGB"[result.channel]
              << " cpu=" << result.expected << " gpu=" << result.actual << '\n';
    CHECK(result.outsideChannels == 0);
    if (!directory.empty()) materials::capture::exportFrame(directory, frame, result, "grid", false, -1, gpu);
}

void testHdrPresentation(Application& app, const char* title, const std::string& exportDirectory) {
    namespace gfx = lug::Graphics;
    namespace vk = gfx::Vulkan;
    using vk::Render::ForwardFrameTest;
    using vk::Render::ImageReadback;
    using Capture = vk::Render::ToneMappingCapture;
    using Mode = Capture::Mode;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = *renderer.getRenderWindow();
    auto& view = static_cast<vk::Render::View&>(*window.getRenderViews().front());
    const bool msaa = renderer.getAntialiasing() != gfx::Renderer::Antialiasing::NoAA;
    ImageReadback readback(renderer.getDevice());
    view.setClearColor({0.03125f, 0.0625f, 0.125f});
    const auto draw = [&](SwapchainStep step = {}) {
        app.getInput().beginFrame();
        if (step.minimum) {
            beginSwapchainFrame(app, title, step);
        } else {
            lug::Window::Event event;
            while (window.pollEvent(event)) CHECK(event.type != lug::Window::Event::Type::Close);
            CHECK(renderer.beginFrame(lug::System::Time{16667}) == gfx::FrameStatus::Ready);
        }
        // One physical pixel near the bottom right, beyond the reduced scene.
        const auto extent = window.getSwapchain().getExtent();
        const auto mx = extent.width - 20, my = extent.height - 20;
        ImGui::GetForegroundDrawList()->AddRectFilled({float(mx), float(my)}, {float(mx + 1), float(my + 1)}, IM_COL32(255, 0, 255, 255));
        auto image = vk::Render::captureGuiFrame(window, readback);
        CHECK(image.width == extent.width && image.height == extent.height);
        for (uint32_t y = my - 1; y <= my + 1; ++y) {
            for (uint32_t x = mx - 1; x <= mx + 1; ++x) {
                std::array<float, 4> c;
                CHECK(image.rgba(x, y, c));
                CHECK((c[0] == 1.f && c[1] == 0.f && c[2] == 1.f) == (x == mx && y == my));
            }
        }
        return image;
    };
    const auto corners = [](const ImageReadback::Pixels& image, VkRect2D area, const lug::Math::Vec3f& clear) {
        const auto left = static_cast<uint32_t>(area.offset.x);
        const auto top = static_cast<uint32_t>(area.offset.y);
        for (auto x : {left, left + area.extent.width - 1}) {
            for (auto y : {top, top + area.extent.height - 1}) {
                std::array<float, 4> c;
                CHECK(image.rgba(x, y, c));
                for (uint8_t i = 0; i < 3; ++i) {
                    CHECK(std::abs(c[i] * 255.f - pbr::evaluateOutput(clear(i), 0.).sdr) <= 1.f);
                }
            }
        }
    };

    const VkRect2D full{{0, 0}, {1280, 720}};
    auto& capture = *view.getRenderTechnique()->getToneMappingCapture();
    const auto frameId = [&]() { return renderer.getRenderStats().frame.frameNumber; };
    const auto verify = [&](vk::Render::View& target, VkRect2D area, VkExtent2D render, VkExtent2D output,
                            Mode mode, uint64_t id, bool save = false) {
        auto& probe = *target.getRenderTechnique()->getToneMappingCapture();
        Capture::Frame frame;
        CHECK(!probe.request());
        CHECK(probe.tryTake(frame) && probe.getState() == Capture::State::Idle);
        CHECK(frame.frameNumber == id && frame.bloomEnabled == renderer.isBloomEnabled());
        CHECK(frame.displayArea.offset.x == area.offset.x && frame.displayArea.offset.y == area.offset.y);
        CHECK(frame.displayArea.extent.width == area.extent.width && frame.displayArea.extent.height == area.extent.height);
        CHECK(frame.before.width == render.width && frame.before.height == render.height);
        CHECK(frame.after.width == output.width && frame.after.height == output.height);
        CHECK(frame.before.format == VK_FORMAT_R16G16B16A16_SFLOAT && frame.after.format == window.getSwapchain().getFormat().format);
        std::array<float, 4> color;
        CHECK(frame.after.rgba(output.width - 20, output.height - 20, color));
        CHECK(!(color[0] == 1.f && color[1] == 0.f && color[2] == 1.f)); // No ImGui marker.
        if (mode == Mode::WithBackground) {
            const auto& bg = frame.background;
            CHECK(bg.width == render.width && bg.height == render.height && bg.format == frame.after.format);
            for (auto x : {0u, bg.width - 1}) {
                for (auto y : {0u, bg.height - 1}) {
                    CHECK(bg.rgba(x, y, color));
                    for (uint8_t i = 0; i < 3; ++i) CHECK(std::abs(color[i] - target.getClearColor()(i)) <= 1.f / 255.f);
                }
            }
            CHECK(bg.rgba(bg.width / 2, bg.height / 2, color));
            CHECK(color[0] == 0.f && color[1] == 0.f && color[2] == 0.f);
        } else {
            CHECK(frame.background.bytes.empty() && frame.background.format == VK_FORMAT_UNDEFINED);
        }
        checkToneMapping(frame, renderer.getPhysicalDeviceInfo()->properties, save ? exportDirectory : std::string{});
        return frame;
    };
    renderer.isBloomEnabled(false);
    CHECK(capture.request(Mode::WithBackground));
    const auto reference = draw();
    verify(view, full, full.extent, full.extent, Mode::WithBackground, frameId());
    corners(reference, full, view.getClearColor());
    if (msaa) ForwardFrameTest::rejectScaledMsaa(renderer, view);
    if (!msaa) {
        // Compare the scaled grid to Materials' native grid with the same linear background.
        const auto testClear = view.getClearColor();
        view.setClearColor(materials::scene::clearColor());
        for (double scale : {0.75, 2.0 / 3.0, 0.5}) {
            ForwardFrameTest::setScale(renderer, view, scale);
            const VkExtent2D render{uint32_t(1280 * scale), uint32_t(720 * scale)};
            for (bool bloom : {false, true}) {
                renderer.isBloomEnabled(bloom);
                CHECK(capture.request(Mode::WithBackground));
                const auto image = draw();
                corners(image, full, view.getClearColor());
                const auto withBackground = verify(view, full, render, full.extent, Mode::WithBackground, frameId(), true);
                if (scale == 2.0 / 3.0) {
                    CHECK(capture.request());
                    draw();
                    const auto pair = verify(view, full, render, full.extent, Mode::Pair, frameId());
                    CHECK(pair.before.bytes == withBackground.before.bytes && pair.after.bytes == withBackground.after.bytes);
                }
                std::cout << "PASS HDR scale=" << scale << " bloom=" << bloom << " corners and 1px GUI\n";
            }
        }
        renderer.isBloomEnabled(false);
        view.setClearColor(testClear);
        // Use a non-integral ratio to expose drift on resize and restore.
        ForwardFrameTest::setScale(renderer, view, 2.0 / 3.0);
        const auto& forward = static_cast<vk::Render::Technique::Forward&>(*view.getRenderTechnique());
        for (const auto step : {SwapchainStep{2, 853, 481}, SwapchainStep{3, 0, 0, true}, SwapchainStep{2, 1280, 720}}) {
            const auto old = window.getSwapchain().getExtent();
            CHECK(capture.request(Mode::WithBackground));
            if (step.width) {
                draw();
                CHECK(capture.getState() == Capture::State::Submitted);
            }
            const auto previousId = frameId();
            const auto image = draw(step);
            // Keep a submitted capture across resize, or a pending request across minimize/restore.
            if (step.width) CHECK(capture.getState() == Capture::State::Ready);
            verify(view, {{0, 0}, old}, {old.width * 2 / 3, old.height * 2 / 3}, old,
                   Mode::WithBackground, step.width ? previousId : frameId());
            const auto extent = forward.getSceneOffscreenImage(0).getExtent();
            CHECK(extent.width == image.width * 2 / 3 && extent.height == image.height * 2 / 3);
            corners(image, {{0, 0}, {image.width, image.height}}, view.getClearColor());
            std::cout << "PASS resize/restore " << extent.width << 'x' << extent.height
                      << " -> " << image.width << 'x' << image.height << '\n';
        }
        ForwardFrameTest::setScale(renderer, view, 1.0);
        CHECK(draw().bytes == reference.bytes);
    }

    // An inset view must cover precisely its rectangle and leave the first view intact.
    gfx::Builder::Camera builder(renderer);
    builder.setFovY(45.f);
    builder.setZNear(0.1f);
    builder.setZFar(100.f);
    auto& scene = view.getCamera()->getParent()->getScene();
    auto* node = scene.createSceneNode("inset camera");
    auto info = view.getInfo();
    info.camera = builder.build();
    CHECK(node && info.camera);
    scene.getRoot().attachChild(*node);
    node->attachCamera(info.camera);
    node->setPosition({0.f, 0.f, 32.f});
    info.viewport.offset = {0.25f, 0.25f};
    info.viewport.extent = {0.5f, 0.5f};
    auto* inset = static_cast<vk::Render::View*>(window.createView(info));
    CHECK(inset);
    inset->setClearColor({0.25f, 0.125f, 0.0625f});
    for (double scale : {1.0, 0.5}) {
        if (scale != 1.0) {
            if (msaa) break;
            ForwardFrameTest::setScale(renderer, *inset, scale);
        }
        const VkRect2D area{{320, 180}, {640, 360}};
        CHECK(capture.request() && inset->getRenderTechnique()->getToneMappingCapture()->request(Mode::WithBackground));
        const auto image = draw();
        verify(view, full, full.extent, full.extent, Mode::Pair, frameId());
        verify(*inset, area, {uint32_t(640 * scale), uint32_t(360 * scale)}, full.extent, Mode::WithBackground, frameId(), true);
        corners(image, area, inset->getClearColor());
        for (size_t y = 0; y < image.height; ++y) {
            const auto* row = image.bytes.data() + 4 * y * image.width;
            const auto* ref = reference.bytes.data() + 4 * y * image.width;
            const bool inside = y >= 180 && y < 540;
            CHECK(std::equal(row, row + 4 * (inside ? 320 : 1280), ref));
            if (inside) CHECK(std::equal(row + 4 * 960, row + 4 * 1280, ref + 4 * 960));
        }
        std::cout << "PASS inset scale=" << scale << " MSAA=" << msaa << " unchanged outside 640x360 at 320,180\n";
    }

    // A full-sized viewport with a smaller scissor must preserve earlier views,
    // including when the internal edge falls between texels and bloom is on.
    renderer.isBloomEnabled(true);
    const auto underneath = draw();
    info.viewport = view.getInfo().viewport;
    info.scissor.offset = {0.125f, 0.125f};
    info.scissor.extent = {0.125f, 0.125f};
    info.camera = builder.build();
    auto* clipNode = scene.createSceneNode("scissored camera");
    CHECK(clipNode && info.camera);
    scene.getRoot().attachChild(*clipNode);
    clipNode->attachCamera(info.camera);
    clipNode->setPosition({0.f, 0.f, 32.f});
    auto* clipped = static_cast<vk::Render::View*>(window.createView(info));
    CHECK(clipped);
    clipped->setClearColor({0.125f, 0.0625f, 0.25f});
    for (double scale : {1.0, 2.0 / 3.0}) {
        if (scale != 1.0 && msaa) break;
        if (scale != 1.0) ForwardFrameTest::setScale(renderer, *clipped, scale);
        const auto image = draw();
        corners(image, {{160, 90}, {160, 90}}, clipped->getClearColor());
        for (size_t y = 0; y < image.height; ++y) {
            const auto* row = image.bytes.data() + 4 * y * image.width;
            const auto* ref = underneath.bytes.data() + 4 * y * image.width;
            const bool inside = y >= 90 && y < 180;
            CHECK(std::equal(row, row + 4 * (inside ? 160 : 1280), ref));
            if (inside) CHECK(std::equal(row + 4 * 320, row + 4 * 1280, ref + 4 * 320));
        }
        std::cout << "PASS scissored view with bloom scale=" << scale << " MSAA=" << msaa << '\n';
    }
}
