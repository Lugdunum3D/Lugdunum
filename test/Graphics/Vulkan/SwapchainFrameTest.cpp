#include "Application.hpp"
#include "SwapchainFrameTest.hpp"

#include <iostream>
#include <set>
#include <stdexcept>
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

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

// Explicit test-only WSI changes. Production still guards dependent passes.
struct SwapchainFrameTest {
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
        CHECK(changes.requiresRendererReinitialization() == (actual != before));
        API::Swapchain previous = std::move(window._swapchain);
        window._swapchain = std::move(next);
        CHECK(window.rebuildFrameResources(changes));
        if (rebind) {
            rebind(window.getSwapchain());
        }
        window._swapchainStatus.recreated();
        return true;
    }

    static std::vector<VkSemaphore> inspect(Window& window) {
        const auto count = window.getSwapchain().getImages().size();
        CHECK(count && window._currentImageIndex == 0);
        CHECK(window._framesData.size() == count);
        CHECK(window._acquireImageDatas.size() == count + 1);
        CHECK(window._guiInstance._framesData.size() == count);
        std::vector<VkSemaphore> semaphores;
        for (const auto& data : window._acquireImageDatas) {
            CHECK(data.imageIdx == -1);
            semaphores.push_back(static_cast<VkSemaphore>(data.completeSemaphore));
        }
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
            // Only the explicit rebuilds below are supported on this isolated surface.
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
