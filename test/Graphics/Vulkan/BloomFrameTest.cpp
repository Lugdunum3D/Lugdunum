#include "Application.hpp"
#include "AllocationProbe.hpp"
#include "SwapchainFrameTest.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <set>
#include <stdexcept>
#include <lug/Graphics/Render/Camera/Camera.hpp>
#include <lug/Graphics/Vulkan/Render/BloomPass.hpp>
#include <lug/Graphics/Vulkan/Render/HdrPass.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

struct BloomFrameTest {
    static std::array<VkPipeline, 4> pipelines(const BloomPass& pass, const HdrPass& hdr) {
        return {static_cast<VkPipeline>(pass._horizontalPipeline), static_cast<VkPipeline>(pass._verticalPipeline),
                static_cast<VkPipeline>(pass._blendPipeline), static_cast<VkPipeline>(hdr._pipeline)};
    }

    static void inspect(const BloomPass& pass, const HdrPass& hdr, const API::Swapchain& chain) {
        const auto count = chain.getImages().size();
        CHECK(pass._framesData.size() == count && static_cast<VkDeviceMemory>(pass._offscreenImagesMemory));
        std::set<VkImage> images;
        std::set<VkSemaphore> signals;
        std::set<VkCommandBuffer> commands;
        const auto checkImage = [&](const API::Image& image, const API::ImageView& view, uint32_t scale) {
            CHECK(image.getFormat() == pass._window.getForwardTargets().bloom);
            CHECK(image.getSampleCount() == VK_SAMPLE_COUNT_1_BIT);
            CHECK(image.getUsage() == ForwardTargets::colorUsage);
            CHECK(static_cast<VkImage>(image) && images.insert(static_cast<VkImage>(image)).second);
            CHECK(static_cast<VkImageView>(view) && view.getImage() == &image);
            CHECK(image.getDeviceMemory() == &pass._offscreenImagesMemory);
            CHECK(image.getDeviceMemoryOffset() + image.getRequirements().size <= pass._offscreenImagesMemory.getSize());
            CHECK(image.getExtent().width == std::max(1u, chain.getExtent().width / scale));
            CHECK(image.getExtent().height == std::max(1u, chain.getExtent().height / scale));
        };
        CHECK(hdr._framesData.size() == count);
        for (size_t index = 0; index < count; ++index) {
            const auto& frame = pass._framesData[index];
            const auto& output = hdr._framesData[index];
            CHECK(frame.fence.getStatus() == VK_SUCCESS && output.fence.getStatus() == VK_SUCCESS);
            CHECK(static_cast<VkFramebuffer>(output.framebuffer) && static_cast<VkFramebuffer>(frame.blendPass.framebuffer));
            CHECK(frame.transferCmdBuffers.size() == 2 && frame.blurPasses.size() == 2);
            for (const auto* signal : {&frame.glowCopyFinishedSemaphore,
                                       &frame.blurFinishedSemaphore, &frame.sampled}) {
                CHECK(static_cast<VkSemaphore>(*signal) && signals.insert(static_cast<VkSemaphore>(*signal)).second);
            }
            for (const auto* cmd : {&frame.graphicsCmdBuffer, &output.commands,
                                    &frame.transferCmdBuffers[0], &frame.transferCmdBuffers[1]}) {
                CHECK(static_cast<VkCommandBuffer>(*cmd) && commands.insert(static_cast<VkCommandBuffer>(*cmd)).second);
            }
            checkImage(frame.blendPass.image, frame.blendPass.imageView, 1);
            for (uint32_t level = 0; level < 2; ++level) {
                const auto& blur = frame.blurPasses[level];
                for (size_t i = 0; i < 2; ++i) {
                    CHECK(static_cast<VkFramebuffer>(blur.framebuffers[i]) && static_cast<VkSampler>(blur.samplers[i]));
                    checkImage(blur.images[i], blur.imagesViews[i], level + 1);
                }
            }
        }
    }

    static bool replace(Renderer& renderer, Window& window, uint32_t minimum) {
        CHECK(window.getRenderViews().size() == 1);
        auto& view = static_cast<View&>(*window.getRenderViews().front());
        auto& forward = static_cast<Technique::Forward&>(*view.getRenderTechnique());
        CHECK(!forward._shadowMapPass && !view.getShadowCascades().layout.count);
        CHECK(forward._bloomPass && forward._hdrPass);
        auto& pass = *forward._bloomPass;
        auto& hdr = *forward._hdrPass;
        const auto before = pass._framesData.size();
        const auto persistent = pipelines(pass, hdr);
        const auto graphics = static_cast<VkCommandPool>(pass._graphicsCommandPool);
        const auto transfer = static_cast<VkCommandPool>(pass._transferQueueCommandPool);
        const auto* cache = pass._texturesDescriptorSetCache.get();
        const auto* capture = forward.getToneMappingCapture();
        const auto& allocator = renderer.getDescriptorSetAllocator();

        // Rebind each pass separately to measure Bloom's allocations in isolation.
        return replaceTestSwapchain(window, minimum, [&](const API::Swapchain& chain) {
            const auto count = chain.getImages().size();
            const bool resized = before != count;
            std::set<const DescriptorSetCache::DescriptorSet*> bindings;
            for (const auto& frame : pass._framesData) {
                bindings.insert(frame.texturesDescriptorSets.begin(), frame.texturesDescriptorSets.end());
            }
            for (const auto& frame : hdr._framesData) {
                if (frame.binding) bindings.insert(frame.binding);
            }
            CHECK(!bindings.empty());
            const auto live = allocator.getStats().descriptorSets;
            {
                AllocationProbe calls;
                CHECK(forward.releasePostProcess(false));
                CHECK(!calls.created && !calls.allocated);
                CHECK(calls.destroyed == (resized ? 5 * before : 0) && calls.freed == (resized ? 1 : 0));
                CHECK(pass._framesData.empty() == resized);
                CHECK(live == allocator.getStats().descriptorSets + (resized ? bindings.size() : 0));
            }
            view.update();
            CHECK(forward.rebuildFrameResources(chain.getImagesViews(), false));
            AllocationProbe calls;
            CHECK(forward.rebuildPostProcess(false));
            inspect(pass, hdr, chain);
            CHECK(!calls.destroyed && !calls.freed && calls.created == (resized ? 5 * count : 0));
            CHECK(calls.allocated == (resized ? 1 : 0));
            CHECK(calls.bytes == (resized ? pass._offscreenImagesMemory.getSize() : 0));
            CHECK(persistent == pipelines(pass, hdr) && graphics == static_cast<VkCommandPool>(pass._graphicsCommandPool));
            CHECK(transfer == static_cast<VkCommandPool>(pass._transferQueueCommandPool));
            CHECK(cache == pass._texturesDescriptorSetCache.get() && capture == forward.getToneMappingCapture());
            std::cout << "Bloom " << before << "->" << count << " images=" << calls.created
                      << " destroyed=" << (resized ? 5 * before : 0) << " bytes=" << pass._offscreenImagesMemory.getSize()
                      << " setsReleased=" << (resized ? bindings.size() : 0) << '\n';
        });
    }
};

} // Render
} // Vulkan
} // Graphics
} // lug

bool replaceBloomSwapchain(Application& app, uint32_t minimum) {
    namespace vk = lug::Graphics::Vulkan;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    return vk::Render::BloomFrameTest::replace(renderer, *renderer.getRenderWindow(), minimum);
}
