#include <utility>
#include <lug/Graphics/Vulkan/API/Builder/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Builder/GraphicsPipeline.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DescriptorSetLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Framebuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/PipelineLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/RenderPass.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Sampler.hpp>
#include <lug/Graphics/Vulkan/Render/HdrPass.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/BloomSampler.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

HdrPass::HdrPass(Renderer& renderer, Window& window, Technique::Forward& forward, GpuProfiler& profiler) :
    _renderer(renderer), _window(window), _forward(forward), _profiler(profiler), _capture(renderer.getDevice()) {}

HdrPass::~HdrPass() {
    _capture.discard();
    for (auto& frame : _framesData) releaseBinding(frame);
}

bool HdrPass::init() {
    _graphicsQueue = _renderer.getDevice().getQueue("queue_graphics");
    _texturesDescriptorSetCache = std::make_unique<DescriptorSetCache::BloomSampler>(_renderer);
    API::Builder::Sampler sampler(_renderer.getDevice());
    sampler.setAddressModeU(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    sampler.setAddressModeV(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    sampler.setAddressModeW(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    sampler.setMinFilter(VK_FILTER_LINEAR);
    sampler.setMagFilter(VK_FILTER_LINEAR);
    sampler.setMipmapMode(VK_SAMPLER_MIPMAP_MODE_LINEAR);
    VkResult result{VK_SUCCESS};
    return _graphicsQueue && sampler.build(_sampler, &result) && initPipeline();
}

bool HdrPass::waitForOutput(uint32_t image) const {
    return _framesData[image].fence.wait();
}

void HdrPass::releaseBinding(FrameData& frame) {
    if (frame.binding) {
        _texturesDescriptorSetCache->free(frame.binding);
        frame.binding = nullptr;
    }
}

bool HdrPass::releaseSwapchainResources(bool rebuildOffscreen) {
    _capture.collect();
    if (_capture.getState() == ToneMappingCapture::State::Submitted) {
        LUG_LOG.error("HdrPass: cannot release a framebuffer with a pending capture");
        return false;
    }
    const auto count = _window.getSwapchain().getImages().size();
    if (!count) return false;
    const auto resized = count != _framesData.size();
    for (auto& frame : _framesData) {
        if (!frame.commands.reset()) return false;
        frame.framebuffer.destroy();
        if (resized || rebuildOffscreen) releaseBinding(frame);
    }
    if (resized) _framesData.clear();
    return true;
}

bool HdrPass::onSwapchainRecreated(API::CommandPool& pool) {
    const auto& swapchain = _window.getSwapchain();
    const auto count = swapchain.getImages().size();
    if (!count || swapchain.getImagesViews().size() != count) return false;
    if (_framesData.empty()) {
        auto& device = _renderer.getDevice();
        API::Builder::CommandBuffer graphics(device, pool);
        graphics.setLevel(VK_COMMAND_BUFFER_LEVEL_PRIMARY);
        API::Builder::Fence fence(device);
        fence.setFlags(VK_FENCE_CREATE_SIGNALED_BIT);
        std::vector<FrameData> next(count);
        VkResult result{VK_SUCCESS};
        for (auto& frame : next) {
            if (!fence.build(frame.fence, &result) || !graphics.build(frame.commands, &result)) return false;
        }
        _framesData.swap(next);
    }
    if (_framesData.size() != count) return false;
    // Only the final HDR pass targets the swapchain, including when bloom is disabled.
    _capture.configure(_forward.getSceneOffscreenImage(0), swapchain.getImages().front());
    for (size_t i = 0; i < _framesData.size(); ++i) {
        API::Builder::Framebuffer builder(_renderer.getDevice());
        builder.setRenderPass(_pipeline.getRenderPass());
        builder.addAttachment(&swapchain.getImagesViews()[i]);
        builder.setWidth(swapchain.getExtent().width);
        builder.setHeight(swapchain.getExtent().height);

        VkResult result{VK_SUCCESS};
        if (!builder.build(_framesData[i].framebuffer, &result)) {
            LUG_LOG.error("HdrPass::onSwapchainRecreated: Can't create HDR framebuffer: {}", result);
            return false;
        }
    }
    return true;
}

bool HdrPass::render(const API::ImageView& imageView, Input input,
                     const std::vector<VkSemaphore>& signalSemaphores,
                     const std::vector<VkSemaphore>& waitSemaphores, uint32_t currentImageIndex) {
    const auto& image = *imageView.getImage();
    FrameData& frameData = _framesData[currentImageIndex];

    // Forward already waited for this image's output fence before reusing its queries.
    // A pending capture may still refer to this fence. Collect before resetting it.
    _capture.collect();
    if (!frameData.commands.reset() || !frameData.commands.begin()) {
        return false;
    }

    _profiler.beginToneMapping(frameData.commands, currentImageIndex);

    // With bloom disabled, HDR samples the scene directly. The usual blend
    // and cleanup passes that transition this image are both skipped.
    const bool samplesScene = input == Input::Scene;
    const VkPipelineStageFlags sceneStages =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
    API::CommandBuffer::CmdPipelineBarrier sceneBarrier{};
    if (samplesScene) {
        sceneBarrier.imageMemoryBarriers.resize(1);
        auto& barrier = sceneBarrier.imageMemoryBarriers.front();
        barrier.image = &image;
        barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        // The last writer is the render pass or the MSAA resolve.
        barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        frameData.commands.pipelineBarrier(sceneBarrier, 0, sceneStages, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    }

    const bool capturing = _capture.recordBefore(frameData.commands, image, _forward.getBackgroundImage(currentImageIndex));

    // The fullscreen triangle samples normalized UVs. The linear sampler scales
    // the scene or bloom composite in HDR before hdr.frag applies tone mapping.
    const auto area = _forward.getDisplayArea();
    frameData.commands.setViewport({{
        static_cast<float>(area.offset.x), static_cast<float>(area.offset.y),
        static_cast<float>(area.extent.width), static_cast<float>(area.extent.height), 0.f, 1.f
    }});
    frameData.commands.setScissor({_forward.getDisplayScissor()});
    frameData.commands.beginRenderPass(*_pipeline.getRenderPass(), {frameData.framebuffer, area, {}});

    frameData.commands.bindPipeline(_pipeline);

    // Get the new (or old) textures descriptor set
    const Render::DescriptorSetCache::DescriptorSet* texturesDescriptorSet = _texturesDescriptorSetCache->allocate(
        _pipeline,
        imageView,
        _sampler
    );

    if (!texturesDescriptorSet) {
        if (capturing) {
            _capture.discard();
        }
        LUG_LOG.error("HdrPass::render: Can't allocate textures descriptor set");
        return false;
    }

    releaseBinding(frameData);
    frameData.binding = texturesDescriptorSet;

    // Bind descriptor set of the texture
    {
        const API::CommandBuffer::CmdBindDescriptors texturesBind{
            /* texturesBind.pipelineLayout     */ *_pipeline.getLayout(),
            /* texturesBind.pipelineBindPoint  */ VK_PIPELINE_BIND_POINT_GRAPHICS,
            /* texturesBind.firstSet           */ 0,
            /* texturesBind.descriptorSets     */ {&texturesDescriptorSet->getDescriptorSet()},
            /* texturesBind.dynamicOffsets     */ {}
        };

        frameData.commands.bindDescriptorSets(texturesBind);
    }

    const API::CommandBuffer::CmdDraw cmdDraw {
        /* cmdDraw.vertexCount */ 3,
        /* cmdDraw.instanceCount */ 1,
        /* cmdDraw.firstVertex */ 0,
        /* cmdDraw.firstInstance */ 0
    };

    frameData.commands.draw(cmdDraw);
    ++_renderer.getCurrentFrameStats().postProcessDrawCalls;
    frameData.commands.endRenderPass();
    _profiler.endToneMapping(frameData.commands, currentImageIndex);
    if (capturing) {
        _capture.recordAfter(frameData.commands, _window.getCurrentImage(), area);
    }

    // Restore the layout expected by the next frame, even if bloom is toggled back on.
    if (samplesScene) {
        auto& barrier = sceneBarrier.imageMemoryBarriers.front();
        std::swap(barrier.oldLayout, barrier.newLayout);
        std::swap(barrier.srcAccessMask, barrier.dstAccessMask);
        frameData.commands.pipelineBarrier(sceneBarrier, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, sceneStages);
    }

    if (!frameData.commands.end()) {
        if (capturing) {
            _capture.discard();
        }
        return false;
    }

    std::vector<VkPipelineStageFlags> waitDstStageMasks(waitSemaphores.size(), VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);
    if (!frameData.fence.reset() ||
        !_graphicsQueue->submit(frameData.commands, signalSemaphores, waitSemaphores, waitDstStageMasks, static_cast<VkFence>(frameData.fence))) {
        if (capturing) {
            _capture.discard();
        }
        LUG_LOG.error("HdrPass::render: Can't submit commandBuffer");
        return false;
    }
    if (capturing) {
        _capture.submitted(frameData.fence, _renderer.getCurrentFrameStats().frameNumber, input == Input::Bloom);
    } else {
        // Captures insert readback work into this interval. Exclude them from timing samples.
        _profiler.submitted(currentImageIndex, _renderer.getCurrentFrameStats().frameNumber);
    }

    return true;
}

bool HdrPass::initPipeline() {
 API::Device &device = _renderer.getDevice();

    API::Builder::GraphicsPipeline graphicsPipelineBuilder(_renderer.getDevice());

    // Set shaders state
    if (!graphicsPipelineBuilder.setShaderFromFile(VK_SHADER_STAGE_VERTEX_BIT, "main", _renderer.getInfo().shadersRoot + "fullscreen-quad.vert.spv")
        || !graphicsPipelineBuilder.setShaderFromFile(VK_SHADER_STAGE_FRAGMENT_BIT, "main", _renderer.getInfo().shadersRoot + "hdr.frag.spv")) {
        LUG_LOG.error("HdrPass::initPipeline: Can't create pipeline's shaders.");
        return false;
    }

    // Set viewport state
    const VkViewport viewport{
        /* viewport.x */ 0.0f,
        /* viewport.y */ 0.0f,
        /* viewport.width */ 0.0f,
        /* viewport.height */ 0.0f,
        /* viewport.minDepth */ 0.0f,
        /* viewport.maxDepth */ 1.0f,
    };

    const VkRect2D scissor{
        /* scissor.offset */{ 0, 0 },
        /* scissor.extent */{ 0, 0 }
    };

    auto viewportState = graphicsPipelineBuilder.getViewportState();
    viewportState.addViewport(viewport);
    viewportState.addScissor(scissor);

    // Set rasterization state
    auto rasterizationState = graphicsPipelineBuilder.getRasterizationState();
    rasterizationState.setCullMode(VK_CULL_MODE_NONE);

    // The HDR input already includes the sky or clear color. Overwrite the presentation target.
    VkPipelineColorBlendAttachmentState colorBlendAttachment{};
    colorBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    auto colorBlendState = graphicsPipelineBuilder.getColorBlendState();
    colorBlendState.addAttachment(colorBlendAttachment);

    // Set dynamic states
    graphicsPipelineBuilder.setDynamicStates({
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR
    });

    std::vector<Vulkan::API::DescriptorSetLayout> descriptorSetLayouts;
    {
        // descriptorSetLayout
        {
            API::Builder::DescriptorSetLayout descriptorSetLayoutBuilder(device);

            // Blur texture
            const VkDescriptorSetLayoutBinding binding{
                /* binding.binding */ 0,
                /* binding.descriptorType */ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                /* binding.descriptorCount */ 1,
                /* binding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                /* binding.pImmutableSamplers */ nullptr
            };

            descriptorSetLayoutBuilder.setBindings({ binding });

            // create descriptor set
            VkResult result{VK_SUCCESS};
            descriptorSetLayouts.resize(1);
            if (!descriptorSetLayoutBuilder.build(descriptorSetLayouts[0], &result)) {
                LUG_LOG.error("HdrPass::initPipeline: Can't create pipeline descriptor: {}", result);
                return false;
            }
        }

        API::Builder::PipelineLayout pipelineLayoutBuilder(device);

        pipelineLayoutBuilder.setDescriptorSetLayouts(std::move(descriptorSetLayouts));

        API::PipelineLayout pipelineLayout;
        VkResult result{VK_SUCCESS};
        if (!pipelineLayoutBuilder.build(pipelineLayout, &result)) {
            LUG_LOG.error("HdrPass::initPipeline: Can't create pipeline layout: {}", result);
            return false;
        }
        graphicsPipelineBuilder.setPipelineLayout(std::move(pipelineLayout));
    }

    // Set render pass
    {
        API::Builder::RenderPass renderPassBuilder(_renderer.getDevice());

        const auto colorFormat = _window.getForwardTargets().presentation;
        const VkSampleCountFlagBits nbSamples = VK_SAMPLE_COUNT_1_BIT;
        const VkAttachmentDescription colorAttachment{
            /* colorAttachment.flags */ 0,
            /* colorAttachment.format */ colorFormat,
            /* colorAttachment.samples */ nbSamples,
            /* colorAttachment.loadOp */ VK_ATTACHMENT_LOAD_OP_LOAD,
            /* colorAttachment.storeOp */ VK_ATTACHMENT_STORE_OP_STORE,
            /* colorAttachment.stencilLoadOp */ VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            /* colorAttachment.stencilStoreOp */ VK_ATTACHMENT_STORE_OP_DONT_CARE,
            /* colorAttachment.initialLayout */ VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            /* colorAttachment.finalLayout */ VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
        };

        auto colorAttachmentIndex = renderPassBuilder.addAttachment(colorAttachment);

        const API::Builder::RenderPass::SubpassDescription subpassDescription{
            /* subpassDescription.pipelineBindPoint */ VK_PIPELINE_BIND_POINT_GRAPHICS,
            /* subpassDescription.inputAttachments */{},
            /* subpassDescription.colorAttachments */{ { colorAttachmentIndex, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL } },
            /* subpassDescription.resolveAttachments */{},
            /* subpassDescription.depthStencilAttachment */{},
            /* subpassDescription.preserveAttachments */{},
        };

        renderPassBuilder.addSubpass(subpassDescription);

        VkResult result{VK_SUCCESS};
        API::RenderPass renderPass;
        if (!renderPassBuilder.build(renderPass, &result)) {
            LUG_LOG.error("HdrPass::initPipeline: Can't create render pass: {}", result);
            return false;
        }

        graphicsPipelineBuilder.setRenderPass(std::move(renderPass), 0);
    }

    // Create pipeline
    {
        VkResult result{VK_SUCCESS};
        if (!graphicsPipelineBuilder.build(_pipeline, &result)) {
            LUG_LOG.error("HdrPass::initPipeline: Can't create pipeline: {}", result);
            return false;
        }
    }

    return true;
}

} // Render
} // Vulkan
} // Graphics
} // lug
