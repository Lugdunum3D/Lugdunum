#include "Application.hpp"
#include "CaptureWindow.hpp"

#include <array>
#include <iostream>
#include <stdexcept>
#include <imgui.h>
#include <lug/Graphics/Render/Camera/Camera.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace {
namespace vk = lug::Graphics::Vulkan;
using lug::Graphics::FrameStatus;
using Capture = vk::Render::ToneMappingCapture;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Count actual driver calls in this isolated test process, including allocations
// that would go unnoticed when the driver recycles the same image handles.
struct Counters {
    unsigned waits{}, swaps{}, images{}, destroyed{}, framebuffers{}, semaphores{};
};
Counters calls;

class Probe {
public:
    Probe() {
        _self = this;
        vkGetPhysicalDeviceSurfaceFormatsKHR = formats;
        vkDeviceWaitIdle = wait;
        vkCreateSwapchainKHR = createSwapchain;
        vkCreateImage = createImage;
        vkDestroyImage = destroyImage;
        vkCreateFramebuffer = createFramebuffer;
        vkCreateSemaphore = createSemaphore;
    }

    ~Probe() {
        vkGetPhysicalDeviceSurfaceFormatsKHR = _formats;
        vkDeviceWaitIdle = _wait;
        vkCreateSwapchainKHR = _swapchain;
        vkCreateImage = _image;
        vkDestroyImage = _destroy;
        vkCreateFramebuffer = _framebuffer;
        vkCreateSemaphore = _semaphore;
        _self = nullptr;
    }

    bool interruptEnumeration{false};

private:
    static VKAPI_ATTR VkResult VKAPI_CALL formats(VkPhysicalDevice device, VkSurfaceKHR surface,
                                                 uint32_t* count, VkSurfaceFormatKHR* values) {
        const auto result = _self->_formats(device, surface, count, values);
        if (result == VK_SUCCESS && values && _self->interruptEnumeration) {
            _self->interruptEnumeration = false;
            return VK_INCOMPLETE;
        }
        return result;
    }

    static VKAPI_ATTR VkResult VKAPI_CALL wait(VkDevice device) {
        ++calls.waits;
        return _self->_wait(device);
    }
    static VKAPI_ATTR VkResult VKAPI_CALL createSwapchain(VkDevice d, const VkSwapchainCreateInfoKHR* info,
                                                        const VkAllocationCallbacks* a, VkSwapchainKHR* out) {
        ++calls.swaps;
        return _self->_swapchain(d, info, a, out);
    }
    static VKAPI_ATTR VkResult VKAPI_CALL createImage(VkDevice d, const VkImageCreateInfo* info,
                                                     const VkAllocationCallbacks* a, VkImage* out) {
        ++calls.images;
        return _self->_image(d, info, a, out);
    }
    static VKAPI_ATTR void VKAPI_CALL destroyImage(VkDevice d, VkImage image, const VkAllocationCallbacks* a) {
        ++calls.destroyed;
        _self->_destroy(d, image, a);
    }
    static VKAPI_ATTR VkResult VKAPI_CALL createFramebuffer(VkDevice d, const VkFramebufferCreateInfo* info,
                                                           const VkAllocationCallbacks* a, VkFramebuffer* out) {
        ++calls.framebuffers;
        return _self->_framebuffer(d, info, a, out);
    }
    static VKAPI_ATTR VkResult VKAPI_CALL createSemaphore(VkDevice d, const VkSemaphoreCreateInfo* info,
                                                         const VkAllocationCallbacks* a, VkSemaphore* out) {
        ++calls.semaphores;
        return _self->_semaphore(d, info, a, out);
    }
    static Probe* _self;
    const PFN_vkGetPhysicalDeviceSurfaceFormatsKHR _formats{vkGetPhysicalDeviceSurfaceFormatsKHR};
    const PFN_vkDeviceWaitIdle _wait{vkDeviceWaitIdle};
    const PFN_vkCreateSwapchainKHR _swapchain{vkCreateSwapchainKHR};
    const PFN_vkCreateImage _image{vkCreateImage};
    const PFN_vkDestroyImage _destroy{vkDestroyImage};
    const PFN_vkCreateFramebuffer _framebuffer{vkCreateFramebuffer};
    const PFN_vkCreateSemaphore _semaphore{vkCreateSemaphore};
};
Probe* Probe::_self = nullptr;
} // namespace

void testSwapchainResources(Application& app, const char* title) {
    auto& renderer = *app.getGraphics().getRenderer();
    auto& window = static_cast<vk::Render::Window&>(*app.getWindow());
    auto& view = static_cast<vk::Render::View&>(*window.getRenderViews().front());
    auto& capture = *view.getRenderTechnique()->getToneMappingCapture();
    const auto count = window.getSwapchain().getImages().size();
    // Use a free camera so Materials' automatic framing cannot mask a pose reset.
    view.getCamera()->getParent()->translate({0.f, 0.f, 1.f});
    const auto pose = view.getCamera()->getViewMatrix();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
    const auto poll = [&]() {
        app.getInput().beginFrame();
        lug::Window::Event event;
        while (window.pollEvent(event)) {
            check(event.type != lug::Window::Event::Type::Close, "unexpected close");
        }
    };
    const auto draw = [&](uint32_t width, uint32_t height) {
        poll();
        const lug::System::Time dt{16667};
        const auto status = renderer.beginFrame(dt);
        if (!width || !height) {
            check(status == FrameStatus::Deferred, "empty surface acquired an image");
            return;
        }
        check(status == FrameStatus::Ready, "acquisition failed");
        const auto& chain = window.getSwapchain();
        check(chain.getImagesViews().size() == count && chain.getExtent().width == width &&
              chain.getExtent().height == height, "swapchain shape");
        check(view.getViewport().extent.width == width && view.getViewport().extent.height == height, "viewport");
        check(view.getScissor().extent.width == width && view.getScissor().extent.height == height, "scissor");
        check(ImGui::GetIO().DisplaySize.x == width && ImGui::GetIO().DisplaySize.y == height, "ImGui size");
        for (uint32_t i = 0; i < count; ++i) {
            check(chain.getImagesViews()[i].getImage() == &chain.getImages()[i], "detached image view");
        }
        app.onFrame(dt);
        check(renderer.endFrame() == FrameStatus::Ready, "presentation failed");
        // A fixed camera sees only the middle column through a very narrow viewport.
        const auto& stats = renderer.getRenderStats().frame;
        check(view.getCamera()->getViewMatrix() == pose, "camera pose changed");
        check(stats.culling.candidatePrimitiveSets == 49 && stats.sceneDrawCalls > 0 &&
              stats.sceneDrawCalls + stats.culling.culledPrimitiveSets == 49, "grid lost after resize");
        if (width == 1 && height == 100) check(stats.sceneDrawCalls == 7, "expected only the middle column");
        if (width >= height) check(stats.sceneDrawCalls == 49, "missing spheres after restore");
    };

    for (unsigned i = 0; i < count + 2; ++i) draw(1280, 720);
    Probe probe;
    calls = {};
    const auto last = renderer.getRenderStats().frame.frameNumber;
    const auto old = static_cast<VkSwapchainKHR>(window.getSwapchain());
    captureTest::resizeWindow(title, 0, 0);
    for (int i = 0; i < 3; ++i) draw(0, 0);
    check(!window.getWidth() && !window.getHeight(), "expected a zero-sized client");
    captureTest::resizeWindow(title, 1280, 720);
    poll();
    probe.interruptEnumeration = true;
    check(renderer.beginFrame({}) == FrameStatus::Deferred && !probe.interruptEnumeration,
          "incomplete surface formats were not deferred");
    check(static_cast<VkSwapchainKHR>(window.getSwapchain()) == old, "premature swapchain replacement");
    check(!calls.waits && !calls.swaps && !calls.images && !calls.destroyed && !calls.framebuffers &&
          !calls.semaphores && last == renderer.getRenderStats().frame.frameNumber, "GPU work on deferred surface");

    for (const auto size : {VkExtent2D{1280, 720}, VkExtent2D{853, 481}, VkExtent2D{1, 100},
                            VkExtent2D{101, 1}, VkExtent2D{1, 1}, VkExtent2D{960, 540}, VkExtent2D{1280, 720}}) {
        const auto previous = window.getSwapchain().getExtent();
        const bool changed = size.width != previous.width || size.height != previous.height;
        // Leave a full triplet pending until the old attachments have been replaced.
        if (changed) {
            check(capture.request(Capture::Mode::WithBackground), "readback unavailable");
            draw(previous.width, previous.height);
            check(capture.getState() == Capture::State::Submitted, "missing pending capture");
        }
        const auto before = renderer.getRenderStats().frame.frameNumber;
        calls = {};
        // Even a half-size view must retain a pixel on the smallest target.
        const float fraction = size.width == 1 && size.height == 1 ? 0.5f : 1.f;
        view.getInfo().viewport.extent = {fraction, fraction};
        view.getInfo().scissor.extent = {fraction, fraction};
        if (changed) {
            // The first (same-size) recreation must retry without another resize notification.
            captureTest::resizeWindow(title, 512, 288);
            captureTest::resizeWindow(title, size.width, size.height);
        }
        draw(size.width, size.height);
        std::cout << "Resize " << size.width << "x" << size.height << " slots=" << count
                  << " waits=" << calls.waits << " swaps=" << calls.swaps << " images=" << calls.images
                  << " destroyed=" << calls.destroyed << " framebuffers=" << calls.framebuffers
                  << " semaphores=" << calls.semaphores << " draws=" << renderer.getRenderStats().frame.sceneDrawCalls
                  << " culled=" << renderer.getRenderStats().frame.culling.culledPrimitiveSets << std::endl;
        check(calls.waits == 1 && calls.swaps == 1 && !calls.semaphores, "duplicate recreation or new semaphores");
        check(calls.framebuffers >= count * 3 && calls.images == calls.destroyed &&
              (changed ? calls.images > 0 : calls.images == 0), "incorrect attachment lifetime");
        check(renderer.getRenderStats().frame.gpu.frameNumber == 0, "stale GPU sample");
        if (changed) {
            Capture::Frame read;
            check(capture.tryTake(read) && read.frameNumber == before, "lost original capture");
            for (const auto* pixels : {&read.before, &read.background, &read.after}) {
                std::array<float, 4> lastPixel;
                check(pixels->width == previous.width && pixels->height == previous.height &&
                      pixels->rgba(previous.width - 1, previous.height - 1, lastPixel), "truncated capture");
            }
        }
        for (bool bloom : {false, true}) {
            renderer.isBloomEnabled(bloom);
            draw(size.width, size.height);
            const auto sample = renderer.getRenderStats().frame.gpu.frameNumber;
            check(!sample || sample > before, "sample crossed a swapchain replacement");
        }
        check(calls.swaps == 1, "unexpected recreation during stable rendering");
    }
    std::cout << "PASS 3 empty frames, VK_INCOMPLETE retry, 7 recreations, 6 retained captures, bloom off/on\n";
}
