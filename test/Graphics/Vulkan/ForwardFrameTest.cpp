#include "Application.hpp"
#include "SwapchainFrameTest.hpp"

#include <iostream>
#include <set>
#include <stdexcept>
#include <lug/Graphics/Render/Camera/Camera.hpp>
#include <lug/Graphics/Vulkan/Render/BloomPass.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace {

// Scope instrumentation to the isolated Forward rebuild, excluding WSI, ImGui and bloom.
class AllocationProbe {
public:
    AllocationProbe() {
        active = this;
        vkCreateImage = create;
        vkDestroyImage = destroy;
        vkAllocateMemory = allocate;
        vkFreeMemory = release;
    }
    AllocationProbe(const AllocationProbe&) = delete;
    AllocationProbe& operator=(const AllocationProbe&) = delete;

    ~AllocationProbe() {
        vkCreateImage = originalCreate;
        vkDestroyImage = originalDestroy;
        vkAllocateMemory = originalAllocate;
        vkFreeMemory = originalRelease;
        active = nullptr;
    }

    size_t created{}, destroyed{}, allocated{}, freed{};
    VkDeviceSize bytes{};
    bool overlap{};

private:
    static VKAPI_ATTR VkResult VKAPI_CALL create(VkDevice device, const VkImageCreateInfo* info,
                                                const VkAllocationCallbacks* callbacks, VkImage* image) {
        ++active->created;
        return active->originalCreate(device, info, callbacks, image);
    }
    static VKAPI_ATTR void VKAPI_CALL destroy(VkDevice device, VkImage image, const VkAllocationCallbacks* callbacks) {
        active->overlap |= active->created != 0;
        ++active->destroyed;
        active->originalDestroy(device, image, callbacks);
    }
    static VKAPI_ATTR VkResult VKAPI_CALL allocate(VkDevice device, const VkMemoryAllocateInfo* info,
                                                  const VkAllocationCallbacks* callbacks, VkDeviceMemory* memory) {
        ++active->allocated;
        active->bytes += info->allocationSize;
        return active->originalAllocate(device, info, callbacks, memory);
    }
    static VKAPI_ATTR void VKAPI_CALL release(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks* callbacks) {
        active->overlap |= active->created != 0 || active->allocated != 0;
        ++active->freed;
        active->originalRelease(device, memory, callbacks);
    }

    static AllocationProbe* active;
    const PFN_vkCreateImage originalCreate{vkCreateImage};
    const PFN_vkDestroyImage originalDestroy{vkDestroyImage};
    const PFN_vkAllocateMemory originalAllocate{vkAllocateMemory};
    const PFN_vkFreeMemory originalRelease{vkFreeMemory};
};
AllocationProbe* AllocationProbe::active = nullptr;

} // namespace

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

struct ForwardFrameTest {
    using Forward = Technique::Forward;

    static size_t descriptors(const Forward& forward) {
        std::set<const DescriptorSetCache::DescriptorSet*> sets;
        for (const auto& frame : forward._framesData) {
            sets.insert(frame.cameraDescriptorSet);
            sets.insert(frame.skyBoxDescriptorSet);
            for (const auto* group : {&frame.lightDescriptorSets, &frame.materialDescriptorSets,
                                      &frame.materialTexturesDescriptorSets}) {
                sets.insert(group->begin(), group->end());
            }
        }
        sets.erase(nullptr);
        return sets.size();
    }

    static VkDeviceSize inspect(const Forward& forward, const API::Swapchain& chain) {
        CHECK(forward._framesData.size() == chain.getImages().size());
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
            for (const auto* attachment : {&fb.skyboxImage, &fb.sceneImage, &fb.glowImage, &fb.depthBuffer,
                                           &fb.sampledSkyboxImage, &fb.sampledSceneImage, &fb.sampledGlowImage}) {
                const auto& image = attachment->image;
                const bool resolved = attachment == &fb.sampledSkyboxImage || attachment == &fb.sampledSceneImage ||
                                      attachment == &fb.sampledGlowImage;
                CHECK(image.getSampleCount() == (resolved ? VK_SAMPLE_COUNT_1_BIT : samples));
                CHECK(static_cast<VkImage>(image) && images.insert(static_cast<VkImage>(image)).second);
                CHECK(static_cast<VkImageView>(attachment->imageView) && attachment->imageView.getImage() == &image);
                CHECK(image.getDeviceMemory() == &fb.memory);
                CHECK(image.getDeviceMemoryOffset() + image.getRequirements().size <= fb.memory.getSize());
                CHECK(image.getExtent().width == chain.getExtent().width && image.getExtent().height == chain.getExtent().height);
            }
        }
        return total;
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

        // Suspend the unchanged dependent passes. No scene submission can use an
        // intermediate image index until all of these passes support variable counts.
        forward._gpuProfiler.discardPendingSamples();
        CHECK(forward._bloomPass->releaseSwapchainResources(true));
        const auto& allocator = renderer.getDescriptorSetAllocator();
        const bool changed = testSwapchainFrameCount(app, [&](const API::Swapchain& chain) {
            const auto before = forward._framesData.size();
            const auto count = chain.getImages().size();
            const bool resize = before != count;
            CHECK(chain.getFormat().format == original.getFormat().format);
            if (resize) CHECK(!forward.onSwapchainRecreated(chain.getImagesViews()));
            const auto borrowed = descriptors(forward);
            const auto live = allocator.getStats().descriptorSets;
            AllocationProbe calls;
            CHECK(forward.rebuildFrameResources(chain.getImagesViews(), false));
            const auto bytes = inspect(forward, chain);
            CHECK(graphics == static_cast<VkCommandPool>(forward._graphicsCommandPool));
            CHECK(transfer == static_cast<VkCommandPool>(forward._transferCommandPool));
            CHECK(!calls.overlap && calls.created == (resize ? count * 7 : 0));
            CHECK(calls.destroyed == (resize ? before * 7 : 0));
            CHECK(calls.allocated == (resize ? count : 0) && calls.freed == (resize ? before : 0));
            CHECK(calls.bytes == (resize ? bytes : 0));
            CHECK(descriptors(forward) == (resize ? 0 : borrowed));
            if (resize) {
                for (const auto& frame : forward._framesData) {
                    CHECK(!frame.cameraBuffer && !frame.bloomBuffer && frame.lightBuffers.empty());
                    CHECK(frame.shadowBuffers.empty() && frame.materialBuffers.empty());
                }
            }
            CHECK(live == allocator.getStats().descriptorSets + (resize ? borrowed : 0));
            std::cout << "Forward " << before << "->" << count << " images=" << calls.created
                      << " destroyed=" << calls.destroyed << " alloc=" << calls.allocated << " freed=" << calls.freed
                      << " bytes=" << bytes << " setsReleased=" << (resize ? borrowed : 0) << '\n';
        });
        inspect(forward, original);
        CHECK(forward._bloomPass->onSwapchainRecreated(true));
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
