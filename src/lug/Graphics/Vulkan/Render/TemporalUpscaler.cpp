#include "TemporalUpscaler.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>
#include <lug/Graphics/Render/Camera/Perspective.hpp>
#include <lug/Graphics/Vulkan/API/Image.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

#if defined(LUG_ENABLE_FSR)
namespace {
void diagnostic(uint32_t type, const wchar_t* message) {
    std::fprintf(stderr, "FSR diagnostic %u: %ls\n", type, message);
}

FfxApiResource resource(const API::Image& image, uint32_t state = FFX_API_RESOURCE_STATE_COMPUTE_READ) {
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = image.getFormat();
    info.extent = {image.getExtent().width, image.getExtent().height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.usage = image.getUsage();
    const auto handle = static_cast<VkImage>(image);
    return ffxApiGetResourceVK(handle, ffxApiGetImageResourceDescriptionVK(handle, info, 0), state);
}

VkImageMemoryBarrier inputBarrier(const API::Image& image, bool depth) {
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.image = static_cast<VkImage>(image);
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.oldLayout = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = depth ? VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.subresourceRange = {static_cast<VkImageAspectFlags>(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1};
    return barrier;
}
} // namespace

TemporalUpscaler::~TemporalUpscaler() {
    if (_context && _provider->api.DestroyContext(&_context, nullptr) != FFX_API_RETURN_OK) {
        LUG_LOG.error("Failed to release the temporal upscaler");
    }
}

bool TemporalUpscaler::init(Renderer& renderer, const RenderResolution& resolution) {
    _provider = FidelityFX::get(renderer);
    if (!_provider) {
        LUG_LOG.error("Temporal Quality requires a supported device and the optional FSR runtime");
        return false;
    }
    auto backend = _provider->backend;
    ffxCreateContextDescUpscale desc{{FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &backend.header}};
    desc.maxRenderSize = {resolution.renderExtent.width, resolution.renderExtent.height};
    desc.maxUpscaleSize = {resolution.displayArea.extent.width, resolution.displayArea.extent.height};
    desc.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
#if defined(LUG_DEBUG)
    desc.flags |= FFX_UPSCALE_ENABLE_DEBUG_CHECKING;
#endif
    desc.fpMessage = diagnostic;
    const auto result = _provider->api.CreateContext(&_context, &desc.header, nullptr);
    if (result != FFX_API_RETURN_OK || !_context) {
        LUG_LOG.error("Failed to create temporal context ({})", static_cast<int>(result));
        return false;
    }
    return true;
}

bool TemporalUpscaler::dispatch(const API::CommandBuffer& commands, const API::Fence& completion,
                               const API::Image& scene, const API::Image& depth, const API::Image& motion, const API::Image& output,
                               const ::lug::Graphics::Render::Camera::Camera& camera, const TemporalJitter& jitter,
                               float elapsedMs, bool reset) {
    const auto* perspective = dynamic_cast<const ::lug::Graphics::Render::Camera::Perspective*>(&camera);
    if (!perspective || !std::isfinite(camera.getZFar()) || !(camera.getZNear() > 0.f && camera.getZFar() > camera.getZNear() &&
                          perspective->getFovY() > 0.f && perspective->getFovY() < 180.f)) {
        LUG_LOG.error("Temporal Quality requires a finite perspective camera");
        return false;
    }
    if (_inFlight[_next] && !_inFlight[_next]->wait()) return false;

    const auto cmd = static_cast<VkCommandBuffer>(commands);
    VkImageMemoryBarrier barriers[] = {
        inputBarrier(scene, false), inputBarrier(depth, true), inputBarrier(motion, false), inputBarrier(output, false)
    };
    // The per-slot output has already been sampled and its HDR fence waited.
    auto& destination = barriers[3];
    destination.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    destination.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    destination.srcAccessMask = 0;
    destination.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
    constexpr VkPipelineStageFlags raster = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    constexpr auto compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    // Order the provider's shared history across consecutive submissions on this graphics queue.
    const VkMemoryBarrier history{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT,
                                  VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
    vkCmdPipelineBarrier(cmd, raster | compute, compute, 0, 1, &history, 0, nullptr, 4, barriers);

    ffxDispatchDescUpscale pass{{FFX_API_DISPATCH_DESC_TYPE_UPSCALE}};
    pass.commandList = cmd;
    pass.color = resource(scene);
    pass.depth = resource(depth);
    pass.motionVectors = resource(motion);
    pass.output = resource(output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    pass.renderSize = {scene.getExtent().width, scene.getExtent().height};
    pass.upscaleSize = {output.getExtent().width, output.getExtent().height};
    pass.jitterOffset = {jitter.x, jitter.y};
    pass.motionVectorScale = {float(pass.renderSize.width), float(pass.renderSize.height)};
    pass.frameTimeDelta = elapsedMs > 0.f && std::isfinite(elapsedMs) ? std::max(1.f, elapsedMs) : 16.667f;
    pass.preExposure = 1.f;
    pass.reset = reset;
    pass.cameraNear = camera.getZNear();
    pass.cameraFar = camera.getZFar();
    pass.cameraFovAngleVertical = perspective->getFovY() * (3.14159265f / 180.f);
    pass.viewSpaceToMetersFactor = 1.f;
    const auto result = _provider->api.Dispatch(&_context, &pass.header);
    if (result != FFX_API_RETURN_OK) {
        LUG_LOG.error("Temporal dispatch failed ({})", static_cast<int>(result));
        return false;
    }
    _inFlight[_next] = &completion;
    _next = (_next + 1) % _inFlight.size();

    for (size_t i = 0; i < 3; ++i) {
        std::swap(barriers[i].srcAccessMask, barriers[i].dstAccessMask);
        std::swap(barriers[i].oldLayout, barriers[i].newLayout);
    }
    destination.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
    destination.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    destination.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    destination.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, compute, raster | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 4, barriers);
    return true;
}

#else

TemporalUpscaler::~TemporalUpscaler() = default;

bool TemporalUpscaler::init(Renderer&, const RenderResolution&) {
    LUG_LOG.error("Temporal Quality requires a build with LUG_ENABLE_FSR=ON");
    return false;
}

bool TemporalUpscaler::dispatch(const API::CommandBuffer&, const API::Fence&, const API::Image&, const API::Image&,
                               const API::Image&, const API::Image&, const ::lug::Graphics::Render::Camera::Camera&,
                               const TemporalJitter&, float, bool) {
    return false;
}
#endif

} // Render
} // Vulkan
} // Graphics
} // lug
