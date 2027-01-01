#include "Mipmaps.hpp"

#include <algorithm>
#include <lug/System/Logger/Logger.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Buffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DescriptorSetLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Builder/PipelineLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ShaderModule.hpp>
#include <lug/Graphics/Vulkan/API/ComputePipeline.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

namespace {
struct CoverageParameters {
    uint32_t phase;
    float cutoff;
    uint32_t repeatMask;
    uint32_t level;
};
}

API::ComputePipeline* Renderer::getMipmapPipeline(bool coverage) {
    auto& cached = coverage ? _coveragePipeline : _mipmapPipeline;
    if (cached) return cached.get();

    const auto filename = getInfo().shadersRoot + (coverage ? "alpha-coverage.comp.spv" : "mipmap.comp.spv");
    API::Builder::ShaderModule shader(_device);
    API::ShaderModule module;
    if (!shader.loadFromFile(filename) || !shader.build(module)) return nullptr;

    API::Builder::DescriptorSetLayout bindings(_device);
    bindings.setBindings({
        {0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1, coverage ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}
    });
    std::vector<API::DescriptorSetLayout> layouts(1);
    if (!bindings.build(layouts.front())) return nullptr;

    API::Builder::PipelineLayout builder(_device);
    builder.setDescriptorSetLayouts(std::move(layouts));
    const uint32_t bytes = coverage ? sizeof(CoverageParameters) : sizeof(uint32_t);
    builder.setPushConstants({{VK_SHADER_STAGE_COMPUTE_BIT, 0, bytes}});
    API::PipelineLayout layout;
    auto pipeline = std::make_unique<API::ComputePipeline>(_device);
    if (!builder.build(layout) || !pipeline->init(module, std::move(layout))) return nullptr;
    cached = std::move(pipeline);
    return cached.get();
}

namespace Render {

bool Mipmaps::prepare(Renderer& renderer, VkFormat format, uint32_t width, uint32_t height) {
    _srgb = format == VK_FORMAT_R8G8B8A8_SRGB;
    _levels = 1;
    for (auto size = std::max(width, height); size > 1; size /= 2) ++_levels;

    // The storage views are UNORM even when the sampled view is sRGB.
    VkImageFormatProperties props{};
    const auto result = vkGetPhysicalDeviceImageFormatProperties(renderer.getPhysicalDeviceInfo()->handle,
        VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, flags(), &props);
    if (result != VK_SUCCESS || props.maxMipLevels < _levels ||
        props.maxExtent.width < width || props.maxExtent.height < height) {
        LUG_LOG.error("Mipmaps: unsupported RGBA8 storage image (query {}, limit {}x{}, {} levels)",
                      result, props.maxExtent.width, props.maxExtent.height, props.maxMipLevels);
        return false;
    }
    if (!renderer.getMipmapPipeline()) {
        LUG_LOG.error("Mipmaps: cannot create compute pipeline for {}mipmap.comp.spv", renderer.getInfo().shadersRoot);
        return false;
    }
    return true;
}

bool Mipmaps::record(Renderer& renderer, const API::Image& image, const API::CommandBuffer& commands,
                     bool alphaWeighted, float cutoff, uint32_t repeatMask) {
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
    constexpr auto dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    constexpr auto general = VK_IMAGE_LAYOUT_GENERAL;
    constexpr auto sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    const auto extent = image.getExtent();

    const auto* pipeline = renderer.getMipmapPipeline();
    if (!pipeline) return false;
    const auto& layout = pipeline->getLayout();
    _views.resize(_levels);
    const bool correct = _srgb && alphaWeighted && cutoff > 0.0f && cutoff < 1.0f && _levels > 2;
    _sets.reserve((_levels - 1) * (correct ? 2u : 1u));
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
    // mipmap.comp reads one uniform mode for the whole chain. Data maps always use a linear average.
    const uint32_t filter = _srgb ? (alphaWeighted ? 2u : 1u) : 0u;
    commands.pushConstants({static_cast<VkPipelineLayout>(layout), VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(filter), &filter});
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
    if (correct && !preserveCoverage(renderer, {extent.width, extent.height}, commands, cutoff, repeatMask)) {
        LUG_LOG.error("Mipmaps: cannot prepare alpha coverage correction under {}", renderer.getInfo().shadersRoot);
        return false;
    }
    barrier(0, _levels, general, sampled, VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT, transfer | compute, consumers);
    return true;
}

bool Mipmaps::preserveCoverage(Renderer& renderer, VkExtent2D size, const API::CommandBuffer& commands,
                               float cutoff, uint32_t repeatMask) {
    const auto* pipeline = renderer.getMipmapPipeline(true);
    if (!pipeline) return false;
    const auto& layout = pipeline->getLayout();
    const auto& device = renderer.getDevice();
    API::Builder::Buffer buffer(device);
    buffer.setQueueFamilyIndices({device.getQueue("queue_graphics")->getQueueFamily()->getIdx()});
    buffer.setSize(6 * sizeof(uint32_t)); // Search in alpha-coverage.comp, shared by all levels of this upload.
    buffer.setUsage(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    API::Builder::DeviceMemory memory(device);
    memory.setMemoryFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!buffer.build(_search) || !memory.addBuffer(_search) || !memory.build(_memory)) return false;

    commands.bindPipeline(*pipeline);
    constexpr auto compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    constexpr auto access = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    API::CommandBuffer::CmdPipelineBarrier sync;
    sync.memoryBarriers.push_back({access, access});
    // Measure level zero once. The single 1x1 texel cannot encode a fractional silhouette.
    for (uint32_t level = 0; level + 1 < _levels; ++level) {
        _sets.push_back(renderer.getDescriptorSetAllocator().allocate(layout.getDescriptorSetLayouts().front()));
        if (!_sets.back()) return false;
        const auto& set = _sets.back().getDescriptorSet();
        set.updateImages(0, 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                         {{VK_NULL_HANDLE, static_cast<VkImageView>(_views[level]), VK_IMAGE_LAYOUT_GENERAL}});
        set.updateBuffers(1, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, {{static_cast<VkBuffer>(_search), 0, VK_WHOLE_SIZE}});
        commands.bindDescriptorSets({layout, VK_PIPELINE_BIND_POINT_COMPUTE, 0, {&set}, {}});
        enum Phase : uint32_t { Reset, Count, Compare, Apply };
        const auto dispatch = [&](Phase phase) {
            commands.pipelineBarrier(sync, 0, compute, compute);
            const CoverageParameters params{phase, cutoff, repeatMask, level};
            commands.pushConstants({static_cast<VkPipelineLayout>(layout), VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), &params});
            if (phase == Count || phase == Apply) {
                commands.dispatch((std::max(1u, size.width >> level) + 7) / 8, (std::max(1u, size.height >> level) + 7) / 8);
            } else {
                commands.dispatch(1, 1);
            }
        };
        dispatch(Reset);
        // Include the unmodified level as a candidate before bisecting the eight alpha bits.
        for (unsigned i = 0; i < (level == 0 ? 1u : 9u); ++i) {
            dispatch(Count);
            dispatch(Compare);
        }
        if (level != 0) dispatch(Apply);
    }
    return true;
}

} // Render
} // Vulkan
} // Graphics
} // lug
