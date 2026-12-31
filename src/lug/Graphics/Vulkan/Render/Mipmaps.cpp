#include "Mipmaps.hpp"

#include <algorithm>
#include <fstream>
#include <lug/System/Logger/Logger.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DescriptorSetLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Builder/PipelineLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ShaderModule.hpp>
#include <lug/Graphics/Vulkan/API/ComputePipeline.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

API::ComputePipeline* Renderer::getMipmapPipeline() {
    if (_mipmapPipelineTried) return _mipmapPipeline.get();
    _mipmapPipelineTried = true;

    const auto filename = getInfo().shadersRoot + "mipmap.comp.spv";
#if !defined(LUG_SYSTEM_ANDROID)
    if (!std::ifstream(filename, std::ios::binary)) {
        LUG_LOG.warn("Mipmaps: {} unavailable, falling back to linear blits when supported", filename);
        return nullptr;
    }
#endif
    API::Builder::ShaderModule shader(_device);
    API::ShaderModule module;
    if (!shader.loadFromFile(filename) || !shader.build(module)) return nullptr;

    API::Builder::DescriptorSetLayout bindings(_device);
    bindings.setBindings({
        {0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}
    });
    std::vector<API::DescriptorSetLayout> layouts(1);
    if (!bindings.build(layouts.front())) return nullptr;

    API::Builder::PipelineLayout builder(_device);
    builder.setDescriptorSetLayouts(std::move(layouts));
    builder.setPushConstants({{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(uint32_t)}});
    API::PipelineLayout layout;
    auto pipeline = std::make_unique<API::ComputePipeline>(_device);
    if (!builder.build(layout) || !pipeline->init(module, std::move(layout))) return nullptr;
    _mipmapPipeline = std::move(pipeline);
    return _mipmapPipeline.get();
}

namespace Render {

Mipmaps::Method Mipmaps::select(Renderer& renderer, VkFormat format, uint32_t width, uint32_t height) {
    _srgb = format == VK_FORMAT_R8G8B8A8_SRGB;
    if ((!_srgb && format != VK_FORMAT_R8G8B8A8_UNORM) || std::max(width, height) <= 1) return Method::None;

    uint32_t levels = 1;
    for (auto size = std::max(width, height); size > 1; size /= 2) ++levels;
    const auto device = renderer.getPhysicalDeviceInfo()->handle;
    const auto supports = [&](VkFormat storage, VkImageUsageFlags extra, VkImageCreateFlags flags) {
        VkImageFormatProperties props{};
        return vkGetPhysicalDeviceImageFormatProperties(device, storage, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | extra,
            flags, &props) == VK_SUCCESS && props.maxMipLevels >= levels &&
            props.maxExtent.width >= width && props.maxExtent.height >= height;
    };

    // sRGB is sampled through a restricted view. Storage writes use the compatible UNORM format.
    const auto queue = renderer.getDevice().getQueue("queue_graphics");
    if (renderer.getPreferences().useComputeMipmaps && (queue->getQueueFamily()->getFlags() & VK_QUEUE_COMPUTE_BIT) &&
        (!_srgb || renderer.isDeviceExtensionLoaded(VK_KHR_MAINTENANCE2_EXTENSION_NAME)) &&
        supports(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_STORAGE_BIT, _srgb ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0) &&
        renderer.getMipmapPipeline()) {
        _method = Method::Compute;
    } else {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(device, format, &props);
        constexpr auto required = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
                                  VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        if ((props.optimalTilingFeatures & required) != required || !supports(format, 0, 0)) {
            LUG_LOG.warn("Mipmaps: linear blit unsupported for format {}, using level zero", int(format));
            return Method::None;
        }
        _method = Method::Blit;
    }
    _levels = levels;
    return _method;
}

bool Mipmaps::record(Renderer& renderer, const API::Image& image, const API::CommandBuffer& commands) {
    // The upload has initialized level zero and placed the whole chain in TRANSFER_DST.
    const auto barrier = [&](uint32_t first, uint32_t count, VkImageLayout oldLayout, VkImageLayout newLayout,
                             VkAccessFlags src, VkAccessFlags dst, VkPipelineStageFlags from, VkPipelineStageFlags to) {
        API::CommandBuffer::CmdPipelineBarrier cmd;
        cmd.imageMemoryBarriers.resize(1);
        auto& b = cmd.imageMemoryBarriers.front();
        b.image = &image;
        b.subresourceRange.baseMipLevel = first;
        b.subresourceRange.levelCount = count;
        b.oldLayout = oldLayout;
        b.newLayout = newLayout;
        b.srcAccessMask = src;
        b.dstAccessMask = dst;
        commands.pipelineBarrier(cmd, 0, from, to);
    };

    constexpr auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
    constexpr auto compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    // Textures may be sampled outside Forward. ALL_COMMANDS only covers stages supported by this queue.
    constexpr auto consumers = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    constexpr auto src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    constexpr auto dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    constexpr auto general = VK_IMAGE_LAYOUT_GENERAL;
    constexpr auto sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    const auto extent = image.getExtent();
    if (_method == Method::Blit) {
        VkOffset3D size{int32_t(extent.width), int32_t(extent.height), 1};
        for (uint32_t level = 1; level < _levels; ++level) {
            barrier(level - 1, 1, dst, src, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, transfer, transfer);
            VkImageBlit region{};
            region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1};
            region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
            region.srcOffsets[1] = size;
            size = {std::max(1, size.x / 2), std::max(1, size.y / 2), 1};
            region.dstOffsets[1] = size;
            commands.blitImage({image, src, image, dst, {region}, VK_FILTER_LINEAR});
        }
        barrier(0, _levels - 1, src, sampled, VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_SHADER_READ_BIT, transfer, consumers);
        barrier(_levels - 1, 1, dst, sampled, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, transfer, consumers);
        return true;
    }

    const auto* pipeline = renderer.getMipmapPipeline();
    if (!pipeline) return false;
    const auto& layout = pipeline->getLayout();
    _views.resize(_levels);
    _sets.reserve(_levels - 1);
    API::Builder::ImageView view(renderer.getDevice(), image);
    view.setFormat(VK_FORMAT_R8G8B8A8_UNORM);
    view.setAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT);
    for (uint32_t level = 0; level < _levels; ++level) {
        view.setBaseMipLevel(level);
        if (!view.build(_views[level])) return false;
    }

    barrier(0, _levels, dst, general, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
            transfer, compute);
    commands.bindPipeline(*pipeline);
    const uint32_t srgb = _srgb ? 1 : 0;
    commands.pushConstants({static_cast<VkPipelineLayout>(layout), VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(srgb), &srgb});
    for (uint32_t level = 1; level < _levels; ++level) {
        _sets.push_back(renderer.getDescriptorSetAllocator().allocate(layout.getDescriptorSetLayouts().front()));
        if (!_sets.back()) return false;
        const auto& set = _sets.back().getDescriptorSet();
        for (uint32_t binding = 0; binding < 2; ++binding) {
            set.updateImages(binding, 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                             {{VK_NULL_HANDLE, static_cast<VkImageView>(_views[level - 1 + binding]), general}});
        }
        commands.bindDescriptorSets({layout, VK_PIPELINE_BIND_POINT_COMPUTE, 0, {&set}, {}});
        commands.dispatch((std::max(1u, extent.width >> level) + 7) / 8, (std::max(1u, extent.height >> level) + 7) / 8);
        if (level + 1 < _levels) {
            barrier(level, 1, general, general, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, compute, compute);
        }
    }
    barrier(0, _levels, general, sampled, VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT, transfer | compute, consumers);
    return true;
}

} // Render
} // Vulkan
} // Graphics
} // lug
