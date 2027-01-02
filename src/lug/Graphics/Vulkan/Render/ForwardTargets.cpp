#include <lug/Graphics/Vulkan/Render/ForwardTargets.hpp>

#include <algorithm>
#include <set>
#include <utility>
#include <lug/Graphics/Vulkan/API/Builder/GraphicsPipeline.hpp>
#include <lug/Graphics/Vulkan/API/Builder/RenderPass.hpp>
#include <lug/Graphics/Vulkan/API/Device.hpp>
#include <lug/Graphics/Vulkan/API/Image.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

bool ForwardTargets::init(const API::Device& device, VkFormat swapchainFormat) {
    // The offscreen background and the swapchain use the same pipeline format.
    presentation = swapchainFormat;
    // Both paths feed the same tone mapper, including the additive bloom composite.
    scene = VK_FORMAT_R16G16B16A16_SFLOAT;
    bloom = VK_FORMAT_R16G16B16A16_SFLOAT;
    depth = API::Image::findSupportedFormat(device,
        {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT},
        VK_IMAGE_TILING_OPTIMAL, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT);
    if (depth == VK_FORMAT_UNDEFINED) {
        return false;
    }

    const auto& gpu = *device.getPhysicalDeviceInfo();
    const auto& limits = gpu.properties.limits;
    _maxExtent = {limits.maxFramebufferWidth, limits.maxFramebufferHeight};
    _supportedSamples = limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts;

    // Format features alone do not guarantee the sample counts for a particular usage.
    const auto includeLimits = [&](VkFormat format, VkImageUsageFlags usage) {
        VkImageFormatProperties properties{};
        if (vkGetPhysicalDeviceImageFormatProperties(gpu.handle, format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                     usage, 0, &properties) != VK_SUCCESS) {
            LUG_LOG.error("ForwardTargets: unsupported image format {} with usage {}", static_cast<int>(format), usage);
            return false;
        }
        _supportedSamples &= properties.sampleCounts;
        _maxExtent.width = std::min(_maxExtent.width, properties.maxExtent.width);
        _maxExtent.height = std::min(_maxExtent.height, properties.maxExtent.height);
        return true;
    };
    for (auto format : std::set<VkFormat>{presentation, scene, bloom}) {
        VkFormatFeatureFlags features = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        if (format == presentation || format == bloom) {
            features |= VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT;
        }
        if (format == scene || format == bloom) {
            features |= VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        }
        if (format == bloom) {
            features |= VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
        }
        if (API::Image::findSupportedFormat(device, {format}, VK_IMAGE_TILING_OPTIMAL, features) == VK_FORMAT_UNDEFINED) {
            LUG_LOG.error("ForwardTargets: missing required {} features (mask {:#x})",
                          format == scene ? "RGBA16F" : "presentation format", features);
            return false;
        }
        if (!includeLimits(format, colorUsage)) {
            return false;
        }
    }
    // Optional single-sample depth input. Keep the native MSAA limits independent.
    VkImageFormatProperties properties{};
    _maxSampledDepthExtent = {};
    if (vkGetPhysicalDeviceImageFormatProperties(gpu.handle, depth, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                 sampledDepthUsage, 0, &properties) == VK_SUCCESS &&
        (properties.sampleCounts & VK_SAMPLE_COUNT_1_BIT)) {
        _maxSampledDepthExtent = {properties.maxExtent.width, properties.maxExtent.height};
    }
    _maxVelocityExtent = {};
    if (vkGetPhysicalDeviceImageFormatProperties(gpu.handle, velocity, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                 colorUsage, 0, &properties) == VK_SUCCESS &&
        (properties.sampleCounts & VK_SAMPLE_COUNT_1_BIT)) {
        _maxVelocityExtent = {properties.maxExtent.width, properties.maxExtent.height};
    }
    return includeLimits(depth, depthUsage);
}

VkSampleCountFlagBits ForwardTargets::sampleCount(Antialiasing aa) {
    switch (aa) {
        case Antialiasing::MSAA2X: return VK_SAMPLE_COUNT_2_BIT;
        case Antialiasing::MSAA4X: return VK_SAMPLE_COUNT_4_BIT;
        case Antialiasing::MSAA8X: return VK_SAMPLE_COUNT_8_BIT;
        case Antialiasing::MSAA16X: return VK_SAMPLE_COUNT_16_BIT;
        default: return VK_SAMPLE_COUNT_1_BIT;
    }
}

bool ForwardTargets::supports(VkExtent2D extent, VkSampleCountFlagBits samples, bool sampleDepth) const {
    if (sampleDepth && (samples != VK_SAMPLE_COUNT_1_BIT || extent.width > _maxSampledDepthExtent.width ||
                        extent.height > _maxSampledDepthExtent.height)) {
        return false;
    }
    return extent.width && extent.height &&
           extent.width <= _maxExtent.width && extent.height <= _maxExtent.height && (_supportedSamples & samples);
}

bool ForwardTargets::supportsVelocity(VkExtent2D extent) const {
    return extent.width && extent.height && extent.width <= _maxVelocityExtent.width && extent.height <= _maxVelocityExtent.height;
}

bool ForwardTargets::configurePipeline(const API::Device& device, API::Builder::GraphicsPipeline& pipeline,
                                       Antialiasing aa, VkImageLayout initialColorLayout, bool motionVectors) const {
    const auto samples = sampleCount(aa);
    pipeline.getMultisampleState().setRasterizationSamples(samples);
    API::Builder::RenderPass builder(device);
    const auto addAttachment = [&](VkFormat format, VkImageLayout initial, VkImageLayout finalLayout) {
        return builder.addAttachment({
            0, format, samples, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
            VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, initial, finalLayout
        });
    };

    // Match Forward::buildFramebuffer and the fragment shader output locations.
    constexpr auto colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    constexpr auto depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    API::Builder::RenderPass::SubpassDescription subpass;
    subpass.colorAttachments = {
        {addAttachment(presentation, initialColorLayout, colorLayout), colorLayout},
        {addAttachment(scene, initialColorLayout, colorLayout), colorLayout},
        {addAttachment(motionVectors ? velocity : bloom, initialColorLayout, colorLayout), colorLayout}
    };
    subpass.depthStencilAttachment = {addAttachment(depth, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout), depthLayout};
    builder.addSubpass(subpass);

    VkResult result{VK_SUCCESS};
    API::RenderPass pass;
    if (!builder.build(pass, &result)) {
        LUG_LOG.error("ForwardTargets: Can't create render pass: {}", result);
        return false;
    }
    pipeline.setRenderPass(std::move(pass), 0);
    return true;
}

} // Render
} // Vulkan
} // Graphics
} // lug
