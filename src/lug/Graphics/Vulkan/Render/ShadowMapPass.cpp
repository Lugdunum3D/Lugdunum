#include <lug/Graphics/Vulkan/Render/ShadowMapPass.hpp>

#include <lug/Graphics/Vulkan/API/Builder/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Image.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Sampler.hpp>
#include <lug/Graphics/Vulkan/API/Device.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

namespace {

constexpr VkImageUsageFlags depthUsage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

VkFormat selectDepthFormat(const PhysicalDeviceInfo& gpu, uint32_t resolution) {
    // The image builder takes a sorted set, so choose the precision in preference order here.
    for (auto format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
        VkImageFormatProperties properties{};
        if (vkGetPhysicalDeviceImageFormatProperties(gpu.handle, format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                     depthUsage, 0, &properties) == VK_SUCCESS &&
            resolution <= properties.maxExtent.width && resolution <= properties.maxExtent.height &&
            (properties.sampleCounts & VK_SAMPLE_COUNT_1_BIT)) {
            return format;
        }
    }
    return VK_FORMAT_UNDEFINED;
}

} // namespace

std::unique_ptr<ShadowMapPass> ShadowMapPass::create(const API::Device& device, uint32_t resolution, std::size_t frameCount) {
    const auto format = selectDepthFormat(*device.getPhysicalDeviceInfo(), resolution);
    if (!resolution || !frameCount || format == VK_FORMAT_UNDEFINED) {
        LUG_LOG.warn("ShadowMapPass: No supported sampled depth target for resolution {}", resolution);
        return nullptr;
    }

    std::unique_ptr<ShadowMapPass> pass{new ShadowMapPass(frameCount)};
    API::Builder::Image image(device);
    image.setPreferedFormats({format});
    image.setFeatureFlags(VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
    image.setExtent({resolution, resolution, 1});
    image.setUsage(depthUsage);
    image.setArrayLayers(1);

    API::Builder::DeviceMemory memory(device);
    memory.setMemoryFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkResult result{VK_SUCCESS};
    for (auto& frame : pass->_frames) {
        if (!image.build(frame.depth, &result)) {
            LUG_LOG.error("ShadowMapPass: Failed to create depth image ({})", result);
            return nullptr;
        }
        if (!memory.addImage(frame.depth)) {
            LUG_LOG.error("ShadowMapPass: No common memory type for depth images");
            return nullptr;
        }
    }
    if (!memory.build(pass->_memory, &result)) {
        LUG_LOG.error("ShadowMapPass: Failed to allocate or bind depth memory ({})", result);
        return nullptr;
    }

    for (auto& frame : pass->_frames) {
        API::Builder::ImageView view(device, frame.depth);
        view.setFormat(format);
        view.setAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT);
        if (!view.build(frame.attachment, &result)) {
            LUG_LOG.error("ShadowMapPass: Failed to create depth attachment view ({})", result);
            return nullptr;
        }
        view.setViewType(VK_IMAGE_VIEW_TYPE_2D_ARRAY);
        if (!view.build(frame.sampledArray, &result)) {
            LUG_LOG.error("ShadowMapPass: Failed to create depth array view ({})", result);
            return nullptr;
        }
    }

    API::Builder::Sampler sampler(device);
    sampler.setMinFilter(VK_FILTER_NEAREST);
    sampler.setMagFilter(VK_FILTER_NEAREST);
    sampler.setMipmapMode(VK_SAMPLER_MIPMAP_MODE_NEAREST);
    sampler.setMaxLod(0.f);
    sampler.setAddressModeU(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER);
    sampler.setAddressModeV(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER);
    sampler.setBorderColor(VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE);
    if (!sampler.build(pass->_sampler, &result)) {
        LUG_LOG.error("ShadowMapPass: Failed to create depth sampler ({})", result);
        return nullptr;
    }

    return pass;
}

} // Render
} // Vulkan
} // Graphics
} // lug
