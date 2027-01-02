#pragma once

#include <lug/Graphics/Renderer.hpp>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

namespace API {
class Device;
namespace Builder {
class GraphicsPipeline;
}
}

namespace Render {

// Fixed for the lifetime of the window's pipelines. Each view supplies its own extent and MSAA.
struct ForwardTargets {
    using Antialiasing = ::lug::Graphics::Renderer::Antialiasing;
    static constexpr VkImageUsageFlags colorUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                                    VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    static constexpr VkImageUsageFlags depthUsage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    static constexpr VkImageUsageFlags sampledDepthUsage = depthUsage | VK_IMAGE_USAGE_SAMPLED_BIT;

    static constexpr VkFormat velocity = VK_FORMAT_R16G16_SFLOAT;
    VkFormat presentation{VK_FORMAT_UNDEFINED};
    VkFormat scene{VK_FORMAT_UNDEFINED};
    VkFormat bloom{VK_FORMAT_UNDEFINED};
    VkFormat depth{VK_FORMAT_UNDEFINED};

    bool init(const API::Device& device, VkFormat swapchainFormat);
    static VkSampleCountFlagBits sampleCount(Antialiasing aa);
    bool supports(VkExtent2D extent, VkSampleCountFlagBits samples, bool sampleDepth) const;
    bool supportsVelocity(VkExtent2D extent) const;
    bool configurePipeline(const API::Device& device, API::Builder::GraphicsPipeline& pipeline,
                           Antialiasing aa, VkImageLayout initialColorLayout, bool motionVectors) const;

private:
    VkSampleCountFlags _supportedSamples{0};
    VkExtent2D _maxExtent{};
    VkExtent2D _maxSampledDepthExtent{};
    VkExtent2D _maxVelocityExtent{};
};

} // Render
} // Vulkan
} // Graphics
} // lug
