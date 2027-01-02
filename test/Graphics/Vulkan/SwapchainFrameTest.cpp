#include "Application.hpp"
#include "CaptureWindow.hpp"
#include "SwapchainFrameTest.hpp"

#include <algorithm>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <imgui.h>
#include <lug/Graphics/Render/Camera/Camera.hpp>
#include <lug/Graphics/Vulkan/Render/SwapchainChanges.hpp>
#include <lug/Graphics/Vulkan/Render/SwapchainConfig.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(std::to_string(__LINE__) + " " #condition); } while (false)

namespace {

// Tone mapping captures precede ImGui. Read the final presentation image
// after the test frame's GUI draws without changing the engine.
class GuiReadback {
public:
    GuiReadback(const API::CommandBuffer& commands, const API::Image& image, ImageReadback& copy)
        : _commands(commands), _image(image), _copy(copy) {
        _active = this;
        vkEndCommandBuffer = end;
    }
    ~GuiReadback() {
        vkEndCommandBuffer = _original;
        _active = nullptr;
    }
    GuiReadback(const GuiReadback&) = delete;
    GuiReadback& operator=(const GuiReadback&) = delete;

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

    static GuiReadback* _active;
    const PFN_vkEndCommandBuffer _original{vkEndCommandBuffer};
    const API::CommandBuffer& _commands;
    const API::Image& _image;
    ImageReadback& _copy;
    bool _recorded{false};
};

GuiReadback* GuiReadback::_active = nullptr;

// Narrow the reported range within the driver's limits for one recreation.
// Never synthesize successful acquisitions, images or synchronization signals.
class SurfaceProbe {
public:
    explicit SurfaceProbe(uint32_t minimum) : requested(minimum) {
        active = this;
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR = capabilities;
        vkCreateSwapchainKHR = create;
        vkDeviceWaitIdle = wait;
        vkAcquireNextImageKHR = acquire;
        vkCreateFramebuffer = framebuffer;
    }
    SurfaceProbe(const SurfaceProbe&) = delete;
    SurfaceProbe& operator=(const SurfaceProbe&) = delete;
    ~SurfaceProbe() {
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR = originalCaps;
        vkCreateSwapchainKHR = originalCreate;
        vkDeviceWaitIdle = originalWait;
        vkAcquireNextImageKHR = originalAcquire;
        vkCreateFramebuffer = originalFramebuffer;
        active = nullptr;
    }

    bool outOfDate{};
    bool failForward{};
    uint32_t requested, negotiated{}, waits{}, creations{}, acquisitions{};
    VkSwapchainKHR previous{}, acquired{};

private:
    static VKAPI_ATTR VkResult VKAPI_CALL framebuffer(VkDevice device, const VkFramebufferCreateInfo* info,
                                                      const VkAllocationCallbacks* allocator, VkFramebuffer* result) {
        // The four-attachment Forward framebuffer follows the GUI rebind.
        if (active->failForward && info->attachmentCount == 4) {
            active->failForward = false;
            return VK_ERROR_OUT_OF_DEVICE_MEMORY;
        }
        return active->originalFramebuffer(device, info, allocator, result);
    }

    static VKAPI_ATTR VkResult VKAPI_CALL capabilities(VkPhysicalDevice device, VkSurfaceKHR surface,
                                                       VkSurfaceCapabilitiesKHR* caps) {
        auto& self = *active;
        const auto result = self.originalCaps(device, surface, caps);
        if (result == VK_SUCCESS) {
            self.requested = std::max(self.requested, caps->minImageCount);
            if (caps->maxImageCount) self.requested = std::min(self.requested, caps->maxImageCount);
            if (self.requested < 3) caps->maxImageCount = self.requested;
            if (self.requested > 3) caps->minImageCount = self.requested;
        }
        return result;
    }

    static VKAPI_ATTR VkResult VKAPI_CALL create(VkDevice device, const VkSwapchainCreateInfoKHR* info,
                                                const VkAllocationCallbacks* allocator, VkSwapchainKHR* chain) {
        auto& self = *active;
        ++self.creations;
        self.previous = info->oldSwapchain;
        self.negotiated = info->minImageCount;
        return self.originalCreate(device, info, allocator, chain);
    }

    static VKAPI_ATTR VkResult VKAPI_CALL wait(VkDevice device) {
        ++active->waits;
        return active->originalWait(device);
    }

    static VKAPI_ATTR VkResult VKAPI_CALL acquire(VkDevice device, VkSwapchainKHR chain, uint64_t timeout,
                                                 VkSemaphore semaphore, VkFence fence, uint32_t* index) {
        auto& self = *active;
        if (self.outOfDate) {
            self.outOfDate = false;
            return VK_ERROR_OUT_OF_DATE_KHR;
        }
        ++self.acquisitions;
        self.acquired = chain;
        return self.originalAcquire(device, chain, timeout, semaphore, fence, index);
    }

    static SurfaceProbe* active;
    const PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR originalCaps{vkGetPhysicalDeviceSurfaceCapabilitiesKHR};
    const PFN_vkCreateSwapchainKHR originalCreate{vkCreateSwapchainKHR};
    const PFN_vkDeviceWaitIdle originalWait{vkDeviceWaitIdle};
    const PFN_vkAcquireNextImageKHR originalAcquire{vkAcquireNextImageKHR};
    const PFN_vkCreateFramebuffer originalFramebuffer{vkCreateFramebuffer};
};
SurfaceProbe* SurfaceProbe::active = nullptr;

} // namespace

// Isolate per-pass allocation checks from the full beginFrame integration tests.
struct SwapchainFrameTest {
    static ImageReadback::Pixels capture(Window& window, ImageReadback& readback) {
        auto& frame = window._guiInstance._framesData.at(window._currentImageIndex);
        GuiReadback probe(frame.commandBuffer, window.getCurrentImage(), readback);
        CHECK(window._renderer.endFrame() == FrameStatus::Ready);
        return probe.take(frame.fence);
    }

    static bool replace(Window& window, uint32_t minimum, const RebindFrames& rebind) {
        SwapchainConfig config;
        CHECK(window.prepareSwapchain(config) == FrameStatus::Ready);
        const auto& caps = window._renderer.getPhysicalDeviceInfo()->swapchain.capabilities;
        if (minimum < caps.minImageCount || (caps.maxImageCount && minimum > caps.maxImageCount)) {
            std::cout << "Unsupported image minimum " << minimum << '\n';
            return false;
        }
        config.minImageCount = minimum;
        CHECK(window._renderer.getDevice().waitIdle());
        API::Swapchain next;
        CHECK(window.buildSwapchain(config, next));
        const auto before = window.getSwapchain().getImages().size();
        const auto actual = next.getImages().size();
        const auto changes = SwapchainChanges::between(window.getSwapchain(), next);
        CHECK(actual >= minimum && !changes.formatChanged && !changes.extentChanged);
        CHECK(changes.imageCountChanged == (actual != before));
        CHECK(!changes.requiresRendererReinitialization());
        API::Swapchain previous = std::move(window._swapchain);
        window._swapchain = std::move(next);
        CHECK(window.rebuildFrameResources(changes));
        if (rebind) {
            rebind(window.getSwapchain());
        }
        window._swapchainStatus.recreated();
        return true;
    }

    static std::vector<VkSemaphore> inspect(Window& window, bool acquired = false) {
        const auto count = window.getSwapchain().getImages().size();
        CHECK(window._currentImageIndex < count && (acquired || !window._currentImageIndex));
        CHECK(window._framesData.size() == count);
        CHECK(window._acquireImageDatas.size() == count + 1);
        CHECK(window._guiInstance._framesData.size() == count);
        std::vector<VkSemaphore> semaphores;
        unsigned assigned = 0;
        for (const auto& data : window._acquireImageDatas) {
            if (data.imageIdx != -1) {
                CHECK(data.imageIdx == static_cast<int>(window._currentImageIndex));
                ++assigned;
            }
            semaphores.push_back(static_cast<VkSemaphore>(data.completeSemaphore));
        }
        CHECK(assigned == (acquired ? 1u : 0u));
        for (const auto& frame : window._framesData) {
            CHECK(!frame.viewsFinished && !frame.lastFrameNumber && !frame.lastViewCount);
            CHECK(frame.cmdBuffers.size() == 2);
            CHECK(static_cast<VkCommandBuffer>(frame.cmdBuffers[0]) && static_cast<VkCommandBuffer>(frame.cmdBuffers[1]));
            semaphores.push_back(static_cast<VkSemaphore>(frame.imageReadySemaphore));
            semaphores.push_back(static_cast<VkSemaphore>(frame.allDrawsFinishedSemaphore));
        }
        for (const auto& view : window.getRenderViews()) {
            const auto& signals = static_cast<View&>(*view)._drawCompleteSemaphores;
            CHECK(signals.size() == count);
            for (const auto& signal : signals) {
                semaphores.push_back(static_cast<VkSemaphore>(signal));
            }
        }
        for (const auto& frame : window._guiInstance._framesData) {
            CHECK(static_cast<VkCommandBuffer>(frame.commandBuffer) && static_cast<VkFramebuffer>(frame.framebuffer));
            CHECK(static_cast<VkFence>(frame.fence) && frame.fence.getStatus() == VK_SUCCESS);
            CHECK(!frame.sampledDepth && frame.texturesDescriptorSets.empty() && frame.textures.empty());
            semaphores.push_back(static_cast<VkSemaphore>(frame.semaphore));
        }
        std::set<VkSemaphore> unique;
        for (auto handle : semaphores) {
            CHECK(handle != VK_NULL_HANDLE && unique.insert(handle).second);
        }
        return semaphores;
    }

    static void draw(Window& window) {
        const int start = ImGui::GetFrameCount();
        for (int i = 0; i < 8; ++i) {
            ::lug::Window::Event event;
            while (window.pollEvent(event)) {
                CHECK(event.type != ::lug::Window::Event::Type::Close);
            }
            // These isolated views have no render technique.
            CHECK(!window._swapchainStatus.needsRecreation());
            CHECK(window.beginFrame(::lug::System::Time{16667}) == FrameStatus::Ready);
            ImGui::SetNextWindowPos({12, 12});
            ImGui::SetNextWindowSize({280, 100});
            ImGui::Begin("Swapchain");
            ImGui::TextUnformatted("Image count transition");
            ImGui::End();
            CHECK(window.render());
            CHECK(window.endFrame() == FrameStatus::Ready);
            CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
        }
        CHECK(ImGui::GetFrameCount() == start + 8);
    }

    static bool run(Renderer& renderer, const RebindFrames& rebind) {
        Window::InitInfo init{};
        init.windowInitInfo = {480, 270, "Lugdunum swapchain test", ::lug::Window::Style::None};
        const auto& original = renderer.getRenderWindow()->getSwapchain();
        if (rebind) {
            init.windowInitInfo.width = static_cast<uint16_t>(original.getExtent().width);
            init.windowInitInfo.height = static_cast<uint16_t>(original.getExtent().height);
        }
        auto window = Window::create(renderer, init);
        CHECK(window && window->initSurface());
        SwapchainConfig config;
        CHECK(window->prepareSwapchain(config) == FrameStatus::Ready);
        CHECK(window->initPresentQueue() && window->buildSwapchain(config, window->_swapchain));
        // Two inactive views exercise independent per-image signals without attaching Forward.
        for (int i = 0; i < 2; ++i) {
            window->getRenderViews().push_back(std::make_unique<View>(renderer, window.get()));
        }
        CHECK(window->rebuildFrameResources({true, true, false}) && window->initGui());
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
        auto signals = inspect(*window);
        draw(*window);
        const auto* context = ImGui::GetCurrentContext();
        const auto* fonts = ImGui::GetIO().Fonts;
        CHECK(window->_guiInstance._textures.size() == 1);
        const auto& textures = window->_guiInstance._textures;
        const auto atlas = textures.begin()->first;
        const auto atlasImage = static_cast<VkImage>(textures.begin()->second->image);
        unsigned transitions = 0;
        for (uint32_t minimum : {3u, 2u, 3u, 4u, 2u, 4u, 3u}) {
            const auto before = window->getSwapchain().getImages().size();
            if (!replace(*window, minimum, rebind)) {
                continue;
            }
            const auto actual = window->getSwapchain().getImages().size();
            const auto updated = inspect(*window);
            CHECK((signals != updated) == (actual != before));
            signals = updated;
            draw(*window);
            CHECK(context == ImGui::GetCurrentContext() && fonts == ImGui::GetIO().Fonts);
            CHECK(textures.size() == 1 && textures.count(atlas) == 1);
            CHECK(static_cast<VkImage>(textures.at(atlas)->image) == atlasImage);
            transitions += actual != before;
            std::cout << "Swapchain minimum=" << minimum << " actual=" << before << "->" << actual
                      << " semaphores=" << signals.size() << " frames=" << ImGui::GetFrameCount() << '\n';
        }
        CHECK(renderer.getDevice().waitIdle());
        if (rebind) {
            rebind(original);
        }
        std::cout << "Image count changes=" << transitions << " with 2 inactive views and stable ImGui atlas\n";
        return transitions != 0;
    }
};

ImageReadback::Pixels captureGuiFrame(Window& window, ImageReadback& readback) {
    return SwapchainFrameTest::capture(window, readback);
}

} // Render
} // Vulkan
} // Graphics
} // lug

bool replaceTestSwapchain(lug::Graphics::Vulkan::Render::Window& window, uint32_t minimum, const RebindFrames& rebind) {
    return lug::Graphics::Vulkan::Render::SwapchainFrameTest::replace(window, minimum, rebind);
}

bool testSwapchainFrameCount(Application& app, const RebindFrames& rebind) {
    namespace vk = lug::Graphics::Vulkan;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto* context = ImGui::GetCurrentContext();
    const auto support = renderer.getPhysicalDeviceInfo()->swapchain;
    const bool exercised = vk::Render::SwapchainFrameTest::run(renderer, rebind);
    renderer.getPhysicalDeviceInfo()->swapchain = support;
    ImGui::SetCurrentContext(context);
    return exercised;
}

void beginSwapchainFrame(Application& app, const char* title, const SwapchainStep& step) {
    namespace vk = lug::Graphics::Vulkan;
    using lug::Graphics::FrameStatus;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = *renderer.getRenderWindow();
    const auto& chain = window.getSwapchain();
    const auto previous = static_cast<VkSwapchainKHR>(chain);
    const auto before = chain.getImages().size();
    const auto extent = step.width ? VkExtent2D{step.width, step.height} : chain.getExtent();
    const auto* context = ImGui::GetCurrentContext();
    const auto frame = renderer.getRenderStats().frame.frameNumber;
    const auto poll = [&]() {
        lug::Window::Event event;
        while (window.pollEvent(event)) CHECK(event.type != lug::Window::Event::Type::Close);
    };
    vk::Render::SurfaceProbe probe(step.minimum);
    if (step.width) {
        captureTest::resizeWindow(title, step.width, step.height);
    } else {
        HWND hwnd = nullptr;
        if (step.restore) {
            hwnd = captureTest::findWindow(title);
            ShowWindow(hwnd, SW_SHOWMINNOACTIVE);
            poll();
            CHECK(IsIconic(hwnd) && window.isMinimized());
        } else {
            probe.outOfDate = true;
        }
        CHECK(renderer.beginFrame({}) == FrameStatus::Deferred);
        CHECK(!probe.outOfDate && !probe.waits && !probe.creations && !probe.acquisitions);
        CHECK(static_cast<VkSwapchainKHR>(chain) == previous && renderer.getRenderStats().frame.frameNumber == frame);
        if (hwnd) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    }
    poll();
    CHECK(!window.isMinimized() && renderer.beginFrame(lug::System::Time{16667}) == FrameStatus::Ready);
    CHECK(probe.waits == 1 && probe.creations == 1 && probe.acquisitions == 1);
    CHECK(probe.previous == previous && probe.acquired != previous && probe.acquired == static_cast<VkSwapchainKHR>(chain));
    const auto count = chain.getImages().size();
    CHECK(probe.negotiated == probe.requested && count >= probe.negotiated && count == chain.getImagesViews().size());
    CHECK(chain.getExtent().width == extent.width && chain.getExtent().height == extent.height);
    CHECK(ImGui::GetCurrentContext() == context && ImGui::GetIO().DisplaySize.x == extent.width &&
          ImGui::GetIO().DisplaySize.y == extent.height);
    vk::Render::SwapchainFrameTest::inspect(window, true);
    std::cout << "Dynamic trigger=" << (step.width ? "resize" : step.restore ? "restore" : "out-of-date")
              << " minimum=" << probe.negotiated << " actual=" << before << "->" << count
              << " extent=" << extent.width << "x" << extent.height << " views=" << window.getRenderViews().size() << '\n';
}

void testSwapchainRebuildFailure(Application& app) {
    using lug::Graphics::FrameStatus;
    auto& renderer = *app.getGraphics().getRenderer();
    const auto frame = renderer.getRenderStats().frame.frameNumber;
    lug::Graphics::Vulkan::Render::SurfaceProbe probe(4);
    probe.outOfDate = true;
    CHECK(renderer.beginFrame({}) == FrameStatus::Deferred && !probe.outOfDate);
    std::cout << "Injecting one expected Forward framebuffer allocation failure\n";
    probe.failForward = true;
    CHECK(renderer.beginFrame({}) == FrameStatus::Error && !probe.failForward);
    CHECK(probe.waits == 1 && probe.creations == 1 && !probe.acquisitions);
    CHECK(renderer.getRenderStats().frame.frameNumber == frame);
    std::cout << "PASS incomplete swapchain rebuild stopped before acquisition\n";
}
