#include "Application.hpp"
#include "AllocationProbe.hpp"
#include "CaptureWindow.hpp"
#include "GpuProfilerProbe.hpp"
#include "SwapchainFrameTest.hpp"

#include <algorithm>
#include <array>
#include <tuple>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <imgui.h>
#include <lug/Graphics/Render/Camera/Camera.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Vulkan/Render/BloomPass.hpp>
#include <lug/Graphics/Vulkan/Render/ImageReadback.hpp>
#include <lug/Graphics/Vulkan/Render/ShadowMapPass.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(std::to_string(__LINE__) + " " #condition); } while (false)

namespace {

// The normal tone mapping capture precedes ImGui. Append a copy only to the
// test frame's GUI commands to include the inspector without changing the engine.
class InspectorReadback {
public:
    InspectorReadback(const API::CommandBuffer& commands, const API::Image& image, ImageReadback& copy)
        : _commands(commands), _image(image), _copy(copy) {
        _active = this;
        vkEndCommandBuffer = end;
    }
    ~InspectorReadback() {
        vkEndCommandBuffer = _original;
        _active = nullptr;
    }
    InspectorReadback(const InspectorReadback&) = delete;
    InspectorReadback& operator=(const InspectorReadback&) = delete;

    ImageReadback::Pixels take(const API::Fence& fence) {
        CHECK(_recorded);
        _copy.submitted(fence);
        ImageReadback::Pixels result;
        CHECK(fence.wait() && _copy.tryRead(result) == VK_SUCCESS);
        return result;
    }

private:
    static VKAPI_ATTR VkResult VKAPI_CALL end(VkCommandBuffer cmd) {
        auto& self = *_active;
        if (cmd == static_cast<VkCommandBuffer>(self._commands)) {
            const ImageReadback::Access color{VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
            self._recorded = self._copy.record(self._commands, self._image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                                color, {VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_READ_BIT});
        }
        return self._original(cmd);
    }

    static InspectorReadback* _active;
    const PFN_vkEndCommandBuffer _original{vkEndCommandBuffer};
    const API::CommandBuffer& _commands;
    const API::Image& _image;
    ImageReadback& _copy;
    bool _recorded{false};
};

InspectorReadback* InspectorReadback::_active = nullptr;

constexpr unsigned tile = 128;

void checkIdentical(const ImageReadback::Pixels& before, const ImageReadback::Pixels& after) {
    CHECK(before.width == after.width && before.height == after.height && before.format == after.format);
    CHECK(!before.bytes.empty() && before.bytes.size() == after.bytes.size());
    if (before.bytes == after.bytes) return;

    const auto count = size_t(before.width) * before.height;
    CHECK(count && before.bytes.size() % count == 0);
    const auto stride = before.bytes.size() / count;
    size_t different = 0;
    for (size_t i = 0; i < before.bytes.size(); i += stride) {
        if (std::equal(before.bytes.data() + i, before.bytes.data() + i + stride, after.bytes.data() + i)) continue;
        if (++different > 5) continue;
        std::cerr << "Pixel (" << (i / stride) % before.width << "," << (i / stride) / before.width << ")";
        for (size_t j = i; j < i + stride; ++j) {
            std::cerr << " " << unsigned(before.bytes[j]) << "->" << unsigned(after.bytes[j]);
        }
        std::cerr << '\n';
    }
    throw std::runtime_error(std::to_string(different) + " different pixels after swapchain recreation");
}

// Compare actual raw-depth previews, not just distinct Vulkan handles.
void checkPreviews(const ImageReadback::Pixels& pixels, unsigned layers) {
    std::set<std::vector<float>> previews;
    for (unsigned layer = 0; layer < layers; ++layer) {
        std::vector<float> depth;
        for (unsigned y = 0; y < tile; ++y) {
            for (unsigned x = 0; x < tile; ++x) {
                std::array<float, 4> rgba{};
                CHECK(pixels.rgba(layer * tile + x, y, rgba));
                CHECK(rgba[0] == rgba[1] && rgba[0] == rgba[2]);
                depth.push_back(rgba[0]);
            }
        }
        const auto range = std::minmax_element(depth.begin(), depth.end());
        CHECK(*range.first < *range.second);
        CHECK(previews.insert(std::move(depth)).second);
    }
}

} // namespace

struct ShadowFrameTest {
    using Settings = ::lug::Graphics::Render::DirectionalShadowSettings;
    using Filter = ::lug::Graphics::Render::ShadowFilter;
    using Forward = Technique::Forward;

    using Handles = std::tuple<VkPipeline, VkRenderPass, VkSampler, VkSampler, VkSampler>;

    static Handles persistent(const ShadowMapPass& pass) {
        return std::make_tuple(static_cast<VkPipeline>(pass._opaquePipeline),
                               static_cast<VkRenderPass>(*pass._opaquePipeline.getRenderPass()),
                               static_cast<VkSampler>(pass._raw), static_cast<VkSampler>(pass._hard),
                               static_cast<VkSampler>(pass._pcf));
    }

    static void inspect(const ShadowMapPass& pass, size_t count, const Settings& settings) {
        CHECK(pass._frames.size() == count && pass._resolution == settings.resolution);
        CHECK(pass._layerCount == settings.cascadeCount && static_cast<VkDeviceMemory>(pass._memory));
        std::set<VkImage> images;
        std::set<VkImageView> views;
        std::set<VkFramebuffer> targets;
        VkDeviceSize end = 0;
        for (const auto& frame : pass._frames) {
            const auto& depth = frame.depth;
            CHECK(static_cast<VkImage>(depth) && images.insert(static_cast<VkImage>(depth)).second);
            CHECK(depth.getExtent().width == pass._resolution && depth.getExtent().height == pass._resolution);
            CHECK(depth.getFormat() == pass._format && depth.getSampleCount() == VK_SAMPLE_COUNT_1_BIT);
            CHECK(depth.getDeviceMemory() == &pass._memory && depth.getDeviceMemoryOffset() >= end);
            end = depth.getDeviceMemoryOffset() + depth.getRequirements().size;
            CHECK(end <= pass._memory.getSize());
            const auto checkView = [&](const API::ImageView& view) {
                CHECK(view.getImage() == &depth && static_cast<VkImageView>(view));
                CHECK(views.insert(static_cast<VkImageView>(view)).second);
            };
            checkView(frame.sampledArray);
            CHECK(frame.layers.size() == pass._layerCount);
            for (const auto& layer : frame.layers) {
                checkView(layer.attachment);
                CHECK(static_cast<VkFramebuffer>(layer.framebuffer));
                CHECK(targets.insert(static_cast<VkFramebuffer>(layer.framebuffer)).second);
            }
        }
    }

    static bool replace(Window& window, View& view, Forward& forward, const Settings& settings, uint32_t minimum) {
        const auto before = forward._framesData.size();
        const auto* pass = forward._shadowMapPass.get();
        CHECK(bool(pass) == settings.enabled);
        const auto handles = pass ? persistent(*pass) : Handles{};
        return replaceTestSwapchain(window, minimum, [&](const API::Swapchain& chain) {
            const auto count = chain.getImages().size();
            const bool changed = count != before;
            CHECK(window._guiInstance._depthRequests.empty());
            for (const auto& frame : window._guiInstance._framesData) {
                CHECK(!frame.sampledDepth && frame.texturesDescriptorSets.empty());
            }
            CHECK(forward._bloomPass->releaseSwapchainResources(false));
            view.update();
            {
                size_t lightAllocations = 0;
                for (const auto& frame : forward._framesData) lightAllocations += frame.lights != nullptr;
                AllocationProbe calls;
                CHECK(forward.rebuildFrameResources(chain.getImagesViews(), false));
                // Each slot owns seven images in one allocation plus its lazy light buffer.
                // Shadows add one depth array per slot and a single allocation.
                CHECK(!calls.overlap);
                CHECK(calls.created == (changed ? count * (pass ? 8 : 7) : 0));
                CHECK(calls.destroyed == (changed ? before * (pass ? 8 : 7) : 0));
                CHECK(calls.allocated == (changed ? count + settings.enabled : 0));
                CHECK(calls.freed == (changed ? before + lightAllocations + settings.enabled : 0));
                if (changed) {
                    for (const auto& frame : forward._framesData) CHECK(!frame.lightDescriptorSet && !frame.lights);
                }
            }
            CHECK(forward._bloomPass->onSwapchainRecreated(false));
            CHECK(pass == forward._shadowMapPass.get());
            if (pass) {
                CHECK(handles == persistent(*pass));
                inspect(*pass, count, settings);
            }
            std::cout << "Shadow " << before << "->" << count << " layers=" << (pass ? pass->_layerCount : 0)
                      << " resolution=" << settings.resolution << " bytes=" << (pass ? pass->_memory.getSize() : 0)
                      << " format=" << (pass ? pass->_format : VK_FORMAT_UNDEFINED) << '\n';
        });
    }

    static int run(int argc, char* argv[]) {
        const bool dynamic = argc == 3 && std::string(argv[2]) == "--dynamic-image-count";
        const bool profile = dynamic || (argc == 3 && std::string(argv[2]) == "--profile");
        CHECK(argc == 2 || profile);
        const auto resolution = static_cast<uint32_t>(std::stoul(argv[1]));
        Application app;
        constexpr char title[] = "Sponza shadow targets";
        app.getRenderWindowInfo().windowInitInfo.title = title;
        app.getRenderWindowInfo().allowReadback = true;
        app.getGraphicsInfo().rendererInitInfo.gpuProfiling = profile;
        CHECK(app.init(1, argv));
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
        auto& renderer = static_cast<Renderer&>(*app.getGraphics().getRenderer());
        auto& window = static_cast<Window&>(*app.getWindow());
        auto& view = static_cast<View&>(*window.getRenderViews().front());
        auto& forward = static_cast<Forward&>(*view.getRenderTechnique());
        CHECK(renderer.getInfo().gpuProfiling == profile && window.getRenderViews().size() == 1);
        if (profile && !GpuProfilerProbe::supported(renderer)) {
            std::cout << "SKIP graphics timestamps unavailable\n";
            return 77;
        }
        GpuProfilerProbe timings(renderer, window);
        if (!ImageReadback::supports(window.getSwapchain().getImages().front())) {
            std::cout << "SKIP presentation images cannot be copied\n";
            return 77;
        }
        auto* node = view.getCamera()->getParent()->getScene().getRoot().getNode("sun");
        CHECK(node);
        auto* sun = node->getLight();
        CHECK(sun);
        auto settings = sun->getDirectionalShadowSettings();
        settings.resolution = resolution;
        ImageReadback readback(renderer.getDevice());
        ShadowMapOverlay inspector;
        unsigned inspectorFrames = 0;
        std::cout << "Sponza " << renderer.getPhysicalDeviceInfo()->properties.deviceName
                  << " comparison=" << renderer.usesShadowComparison() << '\n';

        const auto draw = [&](bool show, bool capture, SwapchainStep step = {}) {
            app.getInput().beginFrame();
            ::lug::Window::Event event;
            while (window.pollEvent(event)) CHECK(event.type != ::lug::Window::Event::Type::Close);
            const bool recreating = step.minimum || window._swapchainStatus.needsRecreation();
            if (step.minimum) {
                beginSwapchainFrame(app, title, step);
            } else {
                CHECK(renderer.beginFrame(::lug::System::Time{16667}) == FrameStatus::Ready);
            }
            if (recreating) timings.recreated();
            const auto layers = settings.enabled ? settings.cascadeCount : 0u;
            if (show) {
                // Use the real inspector before retirement. For byte comparisons
                // draw only the fixed-size raw previews, without UI text.
                if (!capture) inspector.draw(window, view, renderer.getRenderStats().frame);
                for (uint32_t layer = 0; layer < layers; ++layer) {
                    Gui::DepthDisplay display;
                    display.mode = Gui::DepthDisplay::Mode::Raw;
                    display.layer = layer;
                    const float x = static_cast<float>(layer * tile);
                    ImGui::GetForegroundDrawList()->AddImage(window.getShadowMapTextureId(view, display),
                                                            {x, 0.f}, {x + tile, tile});
                }
            }
            const auto index = window._currentImageIndex;
            auto& gui = window._guiInstance;
            auto& frame = gui._framesData.at(index);
            ImageReadback::Pixels pixels;
            if (capture) {
                InspectorReadback probe(frame.commandBuffer, window.getCurrentImage(), readback);
                CHECK(renderer.endFrame() == FrameStatus::Ready);
                pixels = probe.take(frame.fence);
                if (show) checkPreviews(pixels, layers);
            } else {
                CHECK(renderer.endFrame() == FrameStatus::Ready);
            }
            const auto& stats = renderer.getRenderStats().frame;
            // Inspector readback follows the last timestamp. Unlike a tone
            // mapping capture it does not invalidate this submission.
            timings.presented();
            CHECK(stats.sceneDrawCalls && stats.shadowLayers == layers);
            CHECK((stats.shadowDrawCalls > 0) == settings.enabled);
            CHECK(frame.sampledDepth == (show && layers != 0));
            const auto* pass = forward._shadowMapPass.get();
            CHECK(bool(pass) == settings.enabled);
            CHECK(stats.shadowMaps.allocatedBytes == (pass ? pass->_memory.getSize() : 0));
            for (const auto& request : gui._depthRequests) {
                if (!pass) {
                    CHECK(!request.image.imageView);
                    continue;
                }
                CHECK(request.image.imageView == static_cast<VkImageView>(pass->_frames.at(index).sampledArray));
                CHECK(request.image.sampler == static_cast<VkSampler>(pass->_raw));
                if (request.display.mode != Gui::DepthDisplay::Mode::Raw) ++inspectorFrames;
            }
            return pixels;
        };

        unsigned changes = 0;
        const auto transition = [&](uint32_t minimum, bool show) {
            const auto count = window.getSwapchain().getImages().size();
            const auto before = draw(show, true);
            draw(show, false); // Leave a normal frame in flight, including any inspector reads.
            const auto last = renderer.getRenderStats().frame.frameNumber;
            SwapchainStep step;
            if (dynamic) {
                step.minimum = minimum;
                step.restore = show && minimum == 2 && count == 4;
            } else {
                if (!replace(window, view, forward, settings, minimum)) return;
                timings.recreated();
            }
            const auto after = draw(show, true, step);
            if (dynamic && settings.enabled) {
                inspect(*forward._shadowMapPass, window.getSwapchain().getImages().size(), settings);
            }
            CHECK(renderer.getRenderStats().frame.frameNumber == last + 1);
            checkIdentical(before, after);
            if (profile) {
                for (int i = 0; !renderer.getRenderStats().frame.gpu.frameNumber; ++i) {
                    CHECK(i < 12);
                    draw(show, false);
                }
            }
            changes += count != window.getSwapchain().getImages().size();
            std::cout << "Exact filter=" << static_cast<int>(settings.filter) << " inspector=" << show
                      << " pixels=" << after.width * after.height << '\n';
        };

        constexpr Filter filters[]{Filter::Hard, Filter::PCF2x2, Filter::PCF3x3};
        using AA = ::lug::Graphics::Renderer::Antialiasing;
        for (uint8_t layers = 1; layers <= 4; ++layers) {
            if (profile && (layers == 2 || layers == 3)) {
                renderer.setAntialiasing(layers == 2 ? AA::MSAA4X : AA::NoAA);
                window._swapchainStatus.requestRecreation();
            }
            settings.cascadeCount = layers;
            sun->setDirectionalShadowSettings(settings);
            draw(false, false);
            const auto handles = persistent(*forward._shadowMapPass);
            const auto inspectorBefore = inspectorFrames;
            for (bool show : {false, true}) {
                unsigned step = 0;
                for (uint32_t minimum : {3u, 2u, 3u, 4u, 2u, 4u, 3u}) {
                    if (profile) renderer.isBloomEnabled(step % 2 != 0);
                    settings.filter = renderer.usesShadowComparison() ? filters[step % 3] : Filter::Hard;
                    sun->setDirectionalShadowSettings(settings);
                    transition(minimum, show);
                    CHECK(handles == persistent(*forward._shadowMapPass));
                    ++step;
                }
            }
            CHECK(inspectorFrames > inspectorBefore);
        }

        if (dynamic) {
            // Simultaneous extent/count changes with live inspector reads.
            const auto before = draw(true, true);
            draw(true, false);
            const auto count = window.getSwapchain().getImages().size();
            const auto small = draw(true, true, {2, 960, 540});
            const auto reduced = window.getSwapchain().getImages().size();
            changes += reduced != count;
            CHECK(small.width == 960 && small.height == 540);
            const auto after = draw(true, true, {3, 1280, 720});
            changes += window.getSwapchain().getImages().size() != reduced;
            checkIdentical(before, after);
            std::cout << "Exact resize round trip inspector=1 pixels=" << after.width * after.height << '\n';
        }

        // Ordinary resize and MSAA changes must keep every depth array intact.
        const auto* pass = forward._shadowMapPass.get();
        const auto allocation = static_cast<VkDeviceMemory>(pass->_memory);
        const auto handles = persistent(*pass);
        const auto checkTargets = [&](uint32_t width) {
            const auto pixels = draw(true, true);
            CHECK(pixels.width == width);
            CHECK(forward._framesData.front().framebuffer.antialiasing == renderer.getAntialiasing());
            CHECK(forward._shadowMapPass.get() == pass && persistent(*pass) == handles);
            CHECK(allocation == static_cast<VkDeviceMemory>(pass->_memory));
        };
        captureTest::resizeWindow(title, 960, 540);
        checkTargets(960);
        for (const auto aa : {AA::MSAA4X, AA::NoAA}) {
            renderer.setAntialiasing(aa);
            window._swapchainStatus.requestRecreation();
            checkTargets(960);
        }
        captureTest::resizeWindow(title, 1280, 720);
        checkTargets(1280);
        draw(true, false);
        settings.enabled = false;
        sun->setDirectionalShadowSettings(settings);
        draw(true, false); // The inspector still has last frame's cascade metadata.
        CHECK(!window._guiInstance._depthRequests.empty());
        transition(2, false);
        transition(3, false);
        settings.enabled = true;
        sun->setDirectionalShadowSettings(settings);
        draw(true, true);
        settings.resolution = resolution == 1024 ? 2048 : 1024;
        sun->setDirectionalShadowSettings(settings);
        draw(true, true);
        inspect(*forward._shadowMapPass, window.getSwapchain().getImages().size(), settings);
        timings.report();
        std::cout << "PASS Sponza changes=" << changes << " inspectorFrames=" << inspectorFrames
                  << " resize, MSAA, disable, re-enable and change resolution\n";
        return changes ? 0 : 77;
    }
};

} // Render
} // Vulkan
} // Graphics
} // lug

int main(int argc, char* argv[]) {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        if (argc == 3 && (std::string(argv[1]) == "--endurance" || std::string(argv[1]) == "--endurance-quick")) {
            return testSwapchainEndurance(argv, true);
        }
        return lug::Graphics::Vulkan::Render::ShadowFrameTest::run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "Sponza shadows failed at " << error.what() << '\n';
        return 1;
    }
}
