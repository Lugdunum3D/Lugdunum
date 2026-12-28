#include <lug/Graphics/Vulkan/Render/ShadowMapPass.hpp>

#include <utility>

#include <lug/Graphics/Render/RenderScene.hpp>
#include <lug/Graphics/Render/ShadowCascade.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Framebuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/GraphicsPipeline.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Image.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Builder/PipelineLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/RenderPass.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Sampler.hpp>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Device.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

namespace {

constexpr uint32_t matrixSize = sizeof(Math::Mat4x4f);
static_assert(matrixSize == 64, "Shadow transforms must match the two GLSL mat4 push constants");
constexpr VkImageUsageFlags depthUsage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

VkFormat selectDepthFormat(const PhysicalDeviceInfo& gpu, uint32_t resolution, uint32_t layerCount, bool comparison) {
    const auto& limits = gpu.properties.limits;
    if (resolution > limits.maxFramebufferWidth || resolution > limits.maxFramebufferHeight ||
        resolution > limits.maxViewportDimensions[0] || resolution > limits.maxViewportDimensions[1]) {
        return VK_FORMAT_UNDEFINED;
    }

    // The image builder takes a sorted set, so choose the precision in preference order here.
    for (auto format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
        if (comparison) {
            // Vulkan permits implementation-specific comparison weights without this bit.
            // Require conventional bilinear weights for the optimized kernels.
            VkFormatProperties features{};
            vkGetPhysicalDeviceFormatProperties(gpu.handle, format, &features);
            if (!(features.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)) {
                continue;
            }
        }
        VkImageFormatProperties properties{};
        if (vkGetPhysicalDeviceImageFormatProperties(gpu.handle, format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                     depthUsage, 0, &properties) == VK_SUCCESS &&
            resolution <= properties.maxExtent.width && resolution <= properties.maxExtent.height &&
            layerCount <= properties.maxArrayLayers && (properties.sampleCounts & VK_SAMPLE_COUNT_1_BIT)) {
            return format;
        }
    }
    return VK_FORMAT_UNDEFINED;
}

} // namespace

bool ShadowMapPass::supportsComparison(const Renderer& renderer) {
    return selectDepthFormat(*renderer.getDevice().getPhysicalDeviceInfo(), 1, 1, true) != VK_FORMAT_UNDEFINED;
}

VkDescriptorImageInfo ShadowMapPass::getRawDepth(uint32_t frameIndex) const {
    return {static_cast<VkSampler>(_raw), static_cast<VkImageView>(_frames[frameIndex].sampledArray),
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
}

VkDescriptorImageInfo ShadowMapPass::getLightingDepth(uint32_t frameIndex, bool pcf) const {
    auto info = getRawDepth(frameIndex);
    if (static_cast<VkSampler>(_hard)) {
        info.sampler = static_cast<VkSampler>(pcf ? _pcf : _hard);
    }
    return info;
}

std::unique_ptr<ShadowMapPass> ShadowMapPass::create(const Renderer& renderer, uint32_t resolution,
                                                     std::size_t frameCount, uint32_t layerCount) {
    if (!resolution || !frameCount || !layerCount || layerCount > ::lug::Graphics::Render::MaxShadowCascades) {
        LUG_LOG.warn("ShadowMapPass: Invalid target (resolution {}, frames {}, layers {})", resolution, frameCount, layerCount);
        return nullptr;
    }
    const auto& device = renderer.getDevice();
    const auto format = selectDepthFormat(*device.getPhysicalDeviceInfo(), resolution, layerCount, renderer.usesShadowComparison());
    if (format == VK_FORMAT_UNDEFINED) {
        LUG_LOG.warn("ShadowMapPass: No supported sampled depth target for resolution {} with {} layers", resolution, layerCount);
        return nullptr;
    }

    std::unique_ptr<ShadowMapPass> pass{new ShadowMapPass(format, resolution, layerCount)};
    if (!pass->initPipeline(renderer) || !pass->initFrameResources(renderer, frameCount)) {
        return nullptr;
    }

    VkResult result{VK_SUCCESS};
    API::Builder::Sampler sampler(device);
    sampler.setMinFilter(VK_FILTER_NEAREST);
    sampler.setMagFilter(VK_FILTER_NEAREST);
    sampler.setMipmapMode(VK_SAMPLER_MIPMAP_MODE_NEAREST);
    sampler.setMaxLod(0.f);
    sampler.setAddressModeU(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER);
    sampler.setAddressModeV(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER);
    sampler.setBorderColor(VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE);
    if (!sampler.build(pass->_raw, &result)) {
        LUG_LOG.error("ShadowMapPass: Failed to create raw depth sampler ({})", result);
        return nullptr;
    }

    if (renderer.usesShadowComparison()) {
        sampler.enableComparison(VK_COMPARE_OP_LESS_OR_EQUAL);
        if (!sampler.build(pass->_hard, &result)) {
            LUG_LOG.error("ShadowMapPass: Failed to create hard shadow sampler ({})", result);
            return nullptr;
        }
        sampler.setMinFilter(VK_FILTER_LINEAR);
        sampler.setMagFilter(VK_FILTER_LINEAR);
        if (!sampler.build(pass->_pcf, &result)) {
            LUG_LOG.error("ShadowMapPass: Failed to create PCF sampler ({})", result);
            return nullptr;
        }
    }

    return pass;
}

void ShadowMapPass::destroyFrameResources() {
    _frames.clear();
    _memory.destroy();
}

bool ShadowMapPass::rebuildFrameResources(const Renderer& renderer, std::size_t frameCount) {
    if (!frameCount) {
        return false;
    }
    if (frameCount == _frames.size()) {
        return true;
    }

    // One allocation backs all depth arrays. Drop it before allocating its replacement.
    destroyFrameResources();
    if (!initFrameResources(renderer, frameCount)) {
        destroyFrameResources();
        return false;
    }
    return true;
}

bool ShadowMapPass::initFrameResources(const Renderer& renderer, std::size_t frameCount) {
    const auto& device = renderer.getDevice();
    _frames.resize(frameCount);
    API::Builder::Image image(device);
    image.setPreferedFormats({_format});
    image.setFeatureFlags(VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
    image.setExtent({_resolution, _resolution, 1});
    image.setUsage(depthUsage);
    image.setArrayLayers(_layerCount);

    API::Builder::DeviceMemory memory(device);
    memory.setMemoryFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkResult result{VK_SUCCESS};
    for (auto& frame : _frames) {
        if (!image.build(frame.depth, &result)) {
            LUG_LOG.error("ShadowMapPass: Failed to create depth image ({})", result);
            return false;
        }
        if (!memory.addImage(frame.depth)) {
            LUG_LOG.error("ShadowMapPass: No common memory type for depth images");
            return false;
        }
    }
    if (!memory.build(_memory, &result)) {
        LUG_LOG.error("ShadowMapPass: Failed to allocate or bind depth memory ({})", result);
        return false;
    }

    for (auto& frame : _frames) {
        API::Builder::ImageView view(device, frame.depth);
        view.setFormat(_format);
        view.setAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT);
        view.setViewType(VK_IMAGE_VIEW_TYPE_2D_ARRAY);
        view.setLayerCount(_layerCount);
        if (!view.build(frame.sampledArray, &result)) {
            LUG_LOG.error("ShadowMapPass: Failed to create depth array view ({})", result);
            return false;
        }

        // Each framebuffer writes one slice of the same sampled array.
        frame.layers.resize(_layerCount);
        view.setViewType(VK_IMAGE_VIEW_TYPE_2D);
        view.setLayerCount(1);
        for (uint32_t i = 0; i < _layerCount; ++i) {
            auto& layer = frame.layers[i];
            view.setBaseArrayLayer(i);
            if (!view.build(layer.attachment, &result)) {
                LUG_LOG.error("ShadowMapPass: Failed to create depth view for layer {} ({})", i, result);
                return false;
            }

            API::Builder::Framebuffer framebuffer(device);
            framebuffer.setRenderPass(_opaquePipeline.getRenderPass());
            framebuffer.addAttachment(&layer.attachment);
            framebuffer.setWidth(_resolution);
            framebuffer.setHeight(_resolution);
            framebuffer.setLayers(1);
            if (!framebuffer.build(layer.framebuffer, &result)) {
                LUG_LOG.error("ShadowMapPass: Failed to create framebuffer for layer {} ({})", i, result);
                return false;
            }
        }
    }
    return true;
}

bool ShadowMapPass::initPipeline(const Renderer& renderer) {
    const auto& device = renderer.getDevice();
    API::Builder::GraphicsPipeline pipeline(device);
    if (!pipeline.setShaderFromFile(VK_SHADER_STAGE_VERTEX_BIT, "main", renderer.getInfo().shadersRoot + "shadow-depth.vert.spv")) {
        LUG_LOG.error("ShadowMapPass: Failed to load the depth vertex shader");
        return false;
    }

    // The target has a fixed extent for the lifetime of this pass, independent of the camera viewport.
    const float size = static_cast<float>(_resolution);
    auto viewport = pipeline.getViewportState();
    viewport.addViewport({0.f, 0.f, size, size, 0.f, 1.f});
    viewport.addScissor({{0, 0}, {_resolution, _resolution}});
    pipeline.addInputBinding(sizeof(Math::Vec3f)).addAttributes(VK_FORMAT_R32G32B32_SFLOAT, 0);
    pipeline.setInputAssemblyInfo(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, false);
    auto raster = pipeline.getRasterizationState();
    raster.setCullMode(VK_CULL_MODE_BACK_BIT);
    raster.enableDepthBias(0.f, 0.f, 0.f);
    pipeline.setDynamicStates({VK_DYNAMIC_STATE_DEPTH_BIAS});
    auto depth = pipeline.getDepthStencilState();
    depth.enableDepthTest(VK_COMPARE_OP_LESS_OR_EQUAL);
    depth.enableDepthWrite();

    VkResult result{VK_SUCCESS};
    API::Builder::PipelineLayout layoutBuilder(device);
    layoutBuilder.setPushConstants({{VK_SHADER_STAGE_VERTEX_BIT, 0, 2 * matrixSize}});
    API::PipelineLayout layout;
    if (!layoutBuilder.build(layout, &result)) {
        LUG_LOG.error("ShadowMapPass: Failed to create pipeline layout ({})", result);
        return false;
    }
    pipeline.setPipelineLayout(std::move(layout));

    // The frame's fence protects reuse. Discard its old contents, even if there are no casters.
    API::Builder::RenderPass builder(device);
    VkAttachmentDescription attachment{};
    attachment.format = _format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    API::Builder::RenderPass::SubpassDescription subpass{};
    subpass.depthStencilAttachment = {builder.addAttachment(attachment), attachment.finalLayout};
    builder.addSubpass(subpass);

    API::RenderPass renderPass;
    if (!builder.build(renderPass, &result)) {
        LUG_LOG.error("ShadowMapPass: Failed to create depth render pass ({})", result);
        return false;
    }
    pipeline.setRenderPass(std::move(renderPass), 0);
    if (!pipeline.build(_opaquePipeline, &result)) {
        LUG_LOG.error("ShadowMapPass: Failed to create opaque depth pipeline ({})", result);
        return false;
    }
    return true;
}

bool ShadowMapPass::record(const API::CommandBuffer& commands, uint32_t frameIndex,
                           const ::lug::Graphics::Render::RenderScene& scene,
                           const ::lug::Graphics::Render::DirectionalShadowCascades& cascades, uint32_t& drawCalls,
                           ::lug::Graphics::Render::ShadowMapStats* stats) const {
    drawCalls = 0;
    const auto count = cascades.layout.count;
    if (frameIndex >= _frames.size() || !count || count != _frames[frameIndex].layers.size()) {
        LUG_LOG.error("ShadowMapPass: No matching target for frame {} and {} cascades", frameIndex, count);
        return false;
    }

    // Reject a stale configuration before recording any part of the array.
    const auto& frame = _frames[frameIndex];
    for (uint32_t i = 0; i < count; ++i) {
        const auto& cascade = cascades.layers[i];
        if (!cascade.isValid() || cascade.mapResolution != frame.depth.getExtent().width) {
            LUG_LOG.error("ShadowMapPass: Invalid projection or resolution for layer {}", i);
            return false;
        }
    }

    // Even empty layers need their clear and layout transition.
    for (uint32_t i = 0; i < count; ++i) {
        const auto draws = recordLayer(commands, frame.layers[i].framebuffer, scene, cascades.layers[i]);
        drawCalls += draws;
        if (stats) {
            stats->layers[i].drawCalls += draws;
            stats->layers[i].selectedCasters += static_cast<uint32_t>(cascades.layers[i].casters.primitiveIndices.size());
            stats->emptyLayers += draws == 0;
        }
    }
    if (stats) {
        stats->allocatedBytes += _memory.getSize();
    }

    // A shadow texel can be sampled from any screen pixel. Do not restrict the dependency by region.
    API::CommandBuffer::CmdPipelineBarrier barrier;
    API::CommandBuffer::CmdPipelineBarrier::ImageMemoryBarrier sampled{};
    sampled.image = &frame.depth;
    sampled.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    sampled.subresourceRange.layerCount = count;
    sampled.oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    sampled.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    sampled.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    sampled.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.imageMemoryBarriers.push_back(sampled);
    commands.pipelineBarrier(barrier, 0, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    return true;
}

uint32_t ShadowMapPass::recordLayer(const API::CommandBuffer& commands, const API::Framebuffer& framebuffer,
                                    const ::lug::Graphics::Render::RenderScene& scene,
                                    const ::lug::Graphics::Render::ShadowCascade& cascade) const {
    VkClearValue clear{};
    clear.depthStencil = {1.f, 0};
    const VkRect2D area{{0, 0}, {cascade.mapResolution, cascade.mapResolution}};
    commands.beginRenderPass(*_opaquePipeline.getRenderPass(), {framebuffer, area, {clear}});
    commands.bindPipeline(_opaquePipeline);
    // The receiver already applies the constant term. Set the slope even when it is zero.
    commands.setDepthBias(0.f, 0.f, cascade.slopeBias);

    const auto layout = static_cast<VkPipelineLayout>(*_opaquePipeline.getLayout());
    const Math::Mat4x4f lightViewProjection = cascade.projection * cascade.view;
    commands.pushConstants({layout, VK_SHADER_STAGE_VERTEX_BIT, 0, matrixSize, &lightViewProjection});

    // Indices belong to the full snapshot, including objects outside the camera frustum.
    uint32_t drawCalls = 0;
    for (const auto index : cascade.casters.primitiveIndices) {
        const auto& primitive = scene.getPrimitives()[index];
        const auto& mesh = *primitive.primitiveSet;
        const auto& material = primitive.material;
        // Masked and double-sided materials need their own depth variants.
        if (mesh.mode != ::lug::Graphics::Render::Mesh::PrimitiveSet::Mode::Triangles ||
            !material || material->isDoubleSided() || material->getConstants().alphaCutoff > 0.f ||
            !mesh.position || !mesh.position->_data || !primitive.triangleCount) {
            continue;
        }

        commands.pushConstants({layout, VK_SHADER_STAGE_VERTEX_BIT, matrixSize, matrixSize, &primitive.worldTransform});
        commands.bindVertexBuffer(*static_cast<const API::Buffer*>(mesh.position->_data));
        if (mesh.indices) {
            const auto& indices = mesh.indices->buffer;
            const auto stride = indices.size / indices.elementsCount;
            if (!mesh.indices->_data || (stride != 2 && stride != 4)) {
                continue;
            }
            commands.bindIndexBuffer(*static_cast<const API::Buffer*>(mesh.indices->_data),
                                     stride == 4 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
            commands.drawIndexed({indices.elementsCount, 1});
        } else {
            commands.draw({mesh.position->buffer.elementsCount, 1});
        }
        ++drawCalls;
    }
    commands.endRenderPass();
    return drawCalls;
}

} // Render
} // Vulkan
} // Graphics
} // lug
