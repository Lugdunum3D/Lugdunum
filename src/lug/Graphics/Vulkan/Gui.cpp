#include <algorithm>
#include <cstring>
#include <lug/Graphics/Vulkan/Gui.hpp>

#include <imgui.h>
#include <imgui_freetype.h>

#include <lug/Graphics/Vulkan/API/Builder/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DescriptorSet.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DescriptorSetLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Framebuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/PipelineLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/RenderPass.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Sampler.hpp>
#include <lug/Graphics/Vulkan/Render/Texture.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/GuiTexture.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

Gui::Gui(lug::Graphics::Vulkan::Renderer& renderer, lug::Graphics::Vulkan::Render::Window& window) : _renderer(renderer), _window(window) {
}

Gui::~Gui() {
    destroy();
}

void Gui::destroy() {
    for (auto& frame : _framesData) {
        frame.vertices.unmap();
        frame.indices.unmap();
        frame.uploads.unmap();
        for (const auto* descriptor : frame.texturesDescriptorSets) {
            _texturesDescriptorSetCache->free(descriptor);
        }
    }

    _framesData.clear();
    _texturesDescriptorSetCache.reset();
    _textures.clear();
    _depthRequests.clear();
    _depthPipeline.destroy();
    _atlasSampler.destroy();
    _pipeline.destroy();
    _graphicQueueCommandPool.destroy();
    _graphicQueue = nullptr;
    if (_context) {
        ImGui::SetCurrentContext(_context);
        for (auto* tex : ImGui::GetPlatformIO().Textures) {
            tex->SetTexID(ImTextureID_Invalid);
            tex->SetStatus(ImTextureStatus_Destroyed);
        }
        ImGui::DestroyContext(_context);
        _context = nullptr;
    }
}

bool Gui::init(const std::vector<API::ImageView>& imageViews) {
    IMGUI_CHECKVERSION();
    _context = ImGui::CreateContext();
    ImGui::SetCurrentContext(_context);
    ImGuiIO& io = ImGui::GetIO();
    io.BackendPlatformName = "lug_window";
    io.BackendRendererName = "lug_vulkan";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    io.Fonts->FontLoaderFlags = ImGuiFreeTypeLoaderFlags_NoHinting;
    io.Fonts->TexDesiredFormat = ImTextureFormat_RGBA32;
    ImGui::GetPlatformIO().DrawCallback_ResetRenderState = [](const ImDrawList*, const ImDrawCmd*) {};

    API::Device& device = _renderer.getDevice();
    API::Builder::Sampler sampler(device);
    sampler.setAddressModeU(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    sampler.setAddressModeV(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    if (!sampler.build(_atlasSampler)) {
        LUG_LOG.error("Gui::init: failed to create the font sampler");
        return false;
    }

    // Get graphic queue family and retrieve the first queue
    {
        _graphicQueue = device.getQueue("queue_graphics");
        if (!_graphicQueue) {
            LUG_LOG.error("Gui::init: Can't find graphic queue");
            return false;
        }

    }

    // Create command pool of graphic queue
    {
        VkResult result{VK_SUCCESS};
        API::Builder::CommandPool commandPoolBuilder(device, *_graphicQueue->getQueueFamily());
        if (!commandPoolBuilder.build(_graphicQueueCommandPool, &result)) {
            LUG_LOG.error("Gui::init: Can't create a command pool: {}", result);
            return false;
        }
    }

    API::Builder::CommandBuffer commandBufferBuilder(_renderer.getDevice(), _graphicQueueCommandPool);
    commandBufferBuilder.setLevel(VK_COMMAND_BUFFER_LEVEL_PRIMARY);

    // Create command buffers (as a temporary vector first)
    std::vector<Vulkan::API::CommandBuffer> commandBuffers(imageViews.size());

    // Command buffers
    {
        VkResult result{VK_SUCCESS};
        if (!commandBufferBuilder.build(commandBuffers, &result)) {
            LUG_LOG.error("Gui::init: Can't create the command buffer: {}", result);
            return false;
        }
    }

    // Initialize FrameData's
    _framesData.resize(imageViews.size());
    for (uint32_t i = 0; i < imageViews.size(); ++i) {
        _framesData[i].commandBuffer = std::move(commandBuffers[i]);
    }
    commandBuffers.clear(); // clear the array

    _texturesDescriptorSetCache = std::make_unique<Render::DescriptorSetCache::GuiTexture>(_renderer);

    return initFrameData() && initPipeline(_pipeline, "gui.frag.spv") && initFramebuffers(imageViews);
}

bool Gui::initPipeline(API::GraphicsPipeline& pipeline, const char* fragmentShader) {
    API::Device &device = _renderer.getDevice();

    API::Builder::GraphicsPipeline graphicsPipelineBuilder(_renderer.getDevice());

    // Set shaders state
    if (!graphicsPipelineBuilder.setShaderFromFile(VK_SHADER_STAGE_VERTEX_BIT, "main", _renderer.getInfo().shadersRoot + "gui.vert.spv")
        || !graphicsPipelineBuilder.setShaderFromFile(VK_SHADER_STAGE_FRAGMENT_BIT, "main", _renderer.getInfo().shadersRoot + fragmentShader)) {
        LUG_LOG.error("Gui::initPipeline: Can't load shaders for {}", fragmentShader);
        return false;
    }

    // Set vertex input state
    auto vertexBinding = graphicsPipelineBuilder.addInputBinding(sizeof(ImDrawVert), VK_VERTEX_INPUT_RATE_VERTEX);

    vertexBinding.addAttributes(VK_FORMAT_R32G32_SFLOAT, offsetof(ImDrawVert, pos)); // Position
    vertexBinding.addAttributes(VK_FORMAT_R32G32_SFLOAT, offsetof(ImDrawVert, uv)); // UV
    vertexBinding.addAttributes(VK_FORMAT_R8G8B8A8_UNORM, offsetof(ImDrawVert, col)); // Color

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

    // Set color blend state
    const VkPipelineColorBlendAttachmentState colorBlendAttachment{
        /* colorBlendAttachment.blendEnable */ VK_TRUE,
        /* colorBlendAttachment.srcColorBlendFactor */ VK_BLEND_FACTOR_SRC_ALPHA,
        /* colorBlendAttachment.dstColorBlendFactor */ VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        /* colorBlendAttachment.colorBlendOp */ VK_BLEND_OP_ADD,
        /* colorBlendAttachment.srcAlphaBlendFactor */ VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        /* colorBlendAttachment.dstAlphaBlendFactor */ VK_BLEND_FACTOR_ZERO,
        /* colorBlendAttachment.alphaBlendOp */ VK_BLEND_OP_ADD,
        /* colorBlendAttachment.colorWriteMask */ VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
    };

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

            // Camera uniform buffer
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
                LUG_LOG.error("Gui::initPipeline: Can't create pipeline descriptor: {}", result);
                return false;
            }
        }

        // Keep the ranges identical across GUI pipelines so the vertex transform
        // remains valid when switching between fonts and depth previews.
        static_assert(sizeof(PushConstBlock) == 16 && sizeof(DepthDisplay) == 16 &&
                      offsetof(DepthDisplay, layer) == 12, "Match gui-depth.frag");
        API::Builder::PipelineLayout pipelineLayoutBuilder(device);
        pipelineLayoutBuilder.setPushConstants({
            {VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(PushConstBlock)},
            {VK_SHADER_STAGE_FRAGMENT_BIT, sizeof(PushConstBlock), sizeof(DepthDisplay)}
        });
        pipelineLayoutBuilder.setDescriptorSetLayouts(std::move(descriptorSetLayouts));

        VkResult result{VK_SUCCESS};
        API::PipelineLayout layout;
        if (!pipelineLayoutBuilder.build(layout, &result)) {
            LUG_LOG.error("Gui::initPipeline: Can't create pipeline layout: {}", result);
            return false;
        }
        graphicsPipelineBuilder.setPipelineLayout(std::move(layout));
    }

    // Set render pass
    {
        API::Builder::RenderPass renderPassBuilder(_renderer.getDevice());

        auto colorFormat = _window.getSwapchain().getFormat().format;

        const VkAttachmentDescription colorAttachment{
            /* colorAttachment.flags */ 0,
            /* colorAttachment.format */ colorFormat,
            /* colorAttachment.samples */ VK_SAMPLE_COUNT_1_BIT,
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
            LUG_LOG.error("Gui::initPipeline: Can't create render pass: {}", result);
            return false;
        }

        graphicsPipelineBuilder.setRenderPass(std::move(renderPass), 0);
    }

    VkResult result{VK_SUCCESS};
    if (!graphicsPipelineBuilder.build(pipeline, &result)) {
        LUG_LOG.error("Gui::initPipeline: Can't create pipeline: {}", result);
        return false;
    }

    return true;
}

bool Gui::initFramebuffers(const std::vector<API::ImageView>& imageViews) {
    if (imageViews.size() != _framesData.size()) {
        LUG_LOG.error("Gui::initFramebuffers: unexpected swapchain image count");
        return false;
    }
    const API::RenderPass* renderPass = _pipeline.getRenderPass();

    for (size_t i = 0; i < imageViews.size(); ++i) {
        auto& frame = _framesData[i];
        if (static_cast<VkFramebuffer>(frame.framebuffer) && !releaseFrame(frame)) {
            return false;
        }
        API::Builder::Framebuffer framebufferBuilder(_renderer.getDevice());

        framebufferBuilder.setRenderPass(renderPass);
        framebufferBuilder.addAttachment(&imageViews[i]);
        framebufferBuilder.setWidth(imageViews[i].getImage()->getExtent().width);
        framebufferBuilder.setHeight(imageViews[i].getImage()->getExtent().height);

        VkResult result{VK_SUCCESS};
        if (!framebufferBuilder.build(frame.framebuffer, &result)) {
            LUG_LOG.error("Gui::initFramebuffers: Can't create framebuffer: {}", result);
            return false;
        }
    }

    return true;
}

uint64_t Gui::requestDepthImage(const void* source, const DepthDisplay& display) {
    for (const auto& request : _depthRequests) {
        if (request.source == source && request.display.layer == display.layer && request.display.mode == display.mode &&
            request.display.contrast == display.contrast && request.display.brightness == display.brightness) {
            return request.id;
        }
    }

    // Engine textures and font atlases use aligned pointers. Reserve odd IDs for
    // transient images so even an expired ID can never be cast to a Texture*.
    const auto id = _nextDepthId;
    _nextDepthId += 2;
    _depthRequests.push_back({source, id, display, {}});
    return id;
}

void Gui::publishDepthImage(const void* source, VkDescriptorImageInfo image) {
    for (auto& request : _depthRequests) {
        if (request.source == source) {
            request.image = image;
        }
    }
}

bool Gui::releaseFrame(FrameData& frame) {
    if (!frame.fence.wait() || !frame.commandBuffer.reset()) {
        return false;
    }
    for (const auto* descriptor : frame.texturesDescriptorSets) {
        _texturesDescriptorSetCache->free(descriptor);
    }
    frame.texturesDescriptorSets.clear();
    frame.textures.clear();
    frame.sampledDepth = false;
    return true;
}

bool Gui::waitForDepthReads() {
    for (auto& frame : _framesData) {
        if (frame.sampledDepth && !releaseFrame(frame)) {
            return false;
        }
    }
    return true;
}

bool Gui::beginFrame(const lug::System::Time& elapsedTime, uint32_t currentImageIndex) {
    // Retire this slot before the scene can overwrite its depth attachment.
    if (!releaseFrame(_framesData[currentImageIndex])) {
        return false;
    }
    _depthRequests.clear();
    ImGui::SetCurrentContext(_context);
    auto& io = ImGui::GetIO();
    io.DeltaTime = std::max(elapsedTime.getSeconds<float>(), 0.000001f);
    io.DisplaySize = ImVec2(static_cast<float>(_window.getWidth()), static_cast<float>(_window.getHeight()));
    ImGui::NewFrame();
    return true;
}

bool Gui::endFrame(const std::vector<VkSemaphore>& waitSemaphores, uint32_t currentImageIndex) {
    ImGui::SetCurrentContext(_context);
    ImGui::Render();
    FrameData& frame = _framesData[currentImageIndex];
    auto& cmd = frame.commandBuffer;
    if (!cmd.begin() || !updateTextures(frame) || !updateBuffers(frame)) {
        LUG_LOG.error("Gui::endFrame: failed to prepare draw data");
        return false;
    }

    const auto& data = *ImGui::GetDrawData();
    const auto& origin = data.DisplayPos;
    const auto& scale = data.FramebufferScale;
    const VkExtent2D extent{_window.getWidth(), _window.getHeight()};
    const API::CommandBuffer::CmdBeginRenderPass pass{frame.framebuffer, {{0, 0}, extent}, {}};
    cmd.beginRenderPass(*_pipeline.getRenderPass(), pass);

    const API::GraphicsPipeline* boundPipeline = nullptr;
    const auto bindState = [&]() {
        boundPipeline = &_pipeline;
        cmd.bindPipeline(_pipeline);
        cmd.setViewport({{0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height), 0.0f, 1.0f}});
        if (data.TotalVtxCount && data.TotalIdxCount) {
            cmd.bindVertexBuffers({&frame.vertices.buffer}, {0});
            cmd.bindIndexBuffer(frame.indices.buffer, sizeof(ImDrawIdx) == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
        }

        const float sx = 2.0f / data.DisplaySize.x;
        const float sy = 2.0f / data.DisplaySize.y;
        const PushConstBlock transform{{sx, sy}, {-1.0f - origin.x * sx, -1.0f - origin.y * sy}};
        cmd.pushConstants({static_cast<VkPipelineLayout>(*_pipeline.getLayout()),
                           VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(transform), &transform});
    };

    if (!data.CmdLists.empty()) {
        bindState();
    }
    uint32_t vertexBase = 0;
    uint32_t indexBase = 0;
    for (const auto* list : data.CmdLists) {
        for (const auto& draw : list->CmdBuffer) {
            if (draw.UserCallback) {
                if (draw.UserCallback == ImGui::GetPlatformIO().DrawCallback_ResetRenderState) {
                    bindState();
                } else {
                    draw.UserCallback(list, &draw);
                }
                continue;
            }

            // Clip in framebuffer coordinates. A window may extend beyond the swapchain.
            const auto& clip = draw.ClipRect;
            const float left = std::max(0.0f, (clip.x - origin.x) * scale.x);
            const float top = std::max(0.0f, (clip.y - origin.y) * scale.y);
            const float right = std::min(static_cast<float>(extent.width), (clip.z - origin.x) * scale.x);
            const float bottom = std::min(static_cast<float>(extent.height), (clip.w - origin.y) * scale.y);
            if (right <= left || bottom <= top || !draw.ElemCount) {
                continue;
            }
            const VkRect2D scissor{
                {static_cast<int32_t>(left), static_cast<int32_t>(top)},
                {static_cast<uint32_t>(right) - static_cast<uint32_t>(left),
                 static_cast<uint32_t>(bottom) - static_cast<uint32_t>(top)}
            };
            cmd.setScissor({scissor});

            // Dear ImGui owns dynamic atlases. Application textures use the engine's texture pointer.
            const auto id = draw.GetTexID();
            if (id == ImTextureID_Invalid) {
                LUG_LOG.error("Gui::endFrame: missing texture ID");
                return false;
            }
            const API::GraphicsPipeline* pipeline = &_pipeline;
            const Render::DescriptorSetCache::DescriptorSet* set = nullptr;
            if (id & 1u) {
                const auto request = std::find_if(_depthRequests.begin(), _depthRequests.end(),
                    [id](const DepthRequest& entry) { return entry.id == id; });
                if (request == _depthRequests.end() || !request->image.imageView) {
                    continue; // Expired, inactive view, or no depth target this frame.
                }
                if (!static_cast<VkPipeline>(_depthPipeline) && !initPipeline(_depthPipeline, "gui-depth.frag.spv")) {
                    return false;
                }
                pipeline = &_depthPipeline;
                cmd.pushConstants({static_cast<VkPipelineLayout>(*pipeline->getLayout()), VK_SHADER_STAGE_FRAGMENT_BIT,
                                   sizeof(PushConstBlock), sizeof(DepthDisplay), &request->display});
                set = _texturesDescriptorSetCache->allocate(*pipeline, request->image);
                frame.sampledDepth = true;
            } else {
                const auto atlas = _textures.find(id);
                const auto* texture = reinterpret_cast<const Render::Texture*>(static_cast<uintptr_t>(id));
                set = atlas != _textures.end()
                    ? _texturesDescriptorSetCache->allocate(*pipeline, atlas->second->view, _atlasSampler)
                    : _texturesDescriptorSetCache->allocate(*pipeline, texture->getImageView(), texture->getSampler());
            }
            if (!set) {
                LUG_LOG.error("Gui::endFrame: failed to allocate texture descriptor");
                return false;
            }

            // Both variants share the vertex transform, push constant range and dynamic state.
            if (boundPipeline != pipeline) {
                cmd.bindPipeline(*pipeline);
                boundPipeline = pipeline;
            }
            frame.texturesDescriptorSets.push_back(set);
            cmd.bindDescriptorSets({*pipeline->getLayout(), VK_PIPELINE_BIND_POINT_GRAPHICS, 0, {&set->getDescriptorSet()}, {}});
            cmd.drawIndexed({draw.ElemCount, 1, indexBase + draw.IdxOffset, vertexBase + draw.VtxOffset, 0});
            ++_renderer.getCurrentFrameStats().guiDrawCalls;
        }
        vertexBase += list->VtxBuffer.Size;
        indexBase += list->IdxBuffer.Size;
    }

    cmd.endRenderPass();
    if (!cmd.end() || !frame.fence.reset()) {
        return false;
    }
    VkPipelineStageFlags stages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (frame.sampledDepth) {
        stages |= VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    }
    std::vector<VkPipelineStageFlags> waitStages(waitSemaphores.size(), stages);
    return _graphicQueue->submit(cmd, {static_cast<VkSemaphore>(frame.semaphore)}, waitSemaphores,
                                 waitStages, static_cast<VkFence>(frame.fence));
}

const Vulkan::API::Semaphore& Gui::getSemaphore(uint32_t currentImageIndex) const {
    return _framesData[currentImageIndex].semaphore;
}

void Gui::HostBuffer::unmap() {
    if (data) {
        memory.unmap();
        data = nullptr;
    }
}

bool Gui::ensureBuffer(HostBuffer& storage, VkDeviceSize bytes, VkBufferUsageFlags usage) {
    if (bytes <= storage.capacity) {
        return true;
    }

    storage.unmap();
    storage.capacity = 0;
    storage.buffer.destroy();
    storage.memory.destroy();

    // Allow some headroom for UI growth. The allocation size may include padding
    // and is not the number of bytes addressable through the Vulkan buffer.
    const VkDeviceSize capacity = bytes + bytes / 2;
    auto& device = _renderer.getDevice();
    API::Builder::Buffer buffer(device);
    buffer.setQueueFamilyIndices({_graphicQueue->getQueueFamily()->getIdx()});
    buffer.setSize(capacity);
    buffer.setUsage(usage);
    API::Builder::DeviceMemory memory(device);
    memory.setMemoryFlags(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (!buffer.build(storage.buffer) || !memory.addBuffer(storage.buffer) || !memory.build(storage.memory)) {
        return false;
    }
    storage.data = storage.memory.mapBuffer(storage.buffer);
    if (!storage.data) {
        return false;
    }
    storage.capacity = capacity;
    return true;
}

bool Gui::updateBuffers(FrameData& frame) {
    const auto& data = *ImGui::GetDrawData();
    if (!data.TotalVtxCount || !data.TotalIdxCount) {
        return true;
    }

    if (!ensureBuffer(frame.vertices, data.TotalVtxCount * sizeof(ImDrawVert), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
        !ensureBuffer(frame.indices, data.TotalIdxCount * sizeof(ImDrawIdx), VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) {
        return false;
    }
    auto* vertices = static_cast<ImDrawVert*>(frame.vertices.data);
    auto* indices = static_cast<ImDrawIdx*>(frame.indices.data);
    for (const auto* list : data.CmdLists) {
        if (list->VtxBuffer.Size > 0) {
            std::memcpy(vertices, list->VtxBuffer.Data, list->VtxBuffer.Size * sizeof(ImDrawVert));
            vertices += list->VtxBuffer.Size;
        }
        if (list->IdxBuffer.Size > 0) {
            std::memcpy(indices, list->IdxBuffer.Data, list->IdxBuffer.Size * sizeof(ImDrawIdx));
            indices += list->IdxBuffer.Size;
        }
    }
    return true;
}

bool Gui::initFrameData()
{
    API::Device& device = _renderer.getDevice();

    for (auto& frameData : _framesData) {
        // Build semaphore
        {
            API::Builder::Semaphore semaphoreBuilder(device);

            VkResult result{ VK_SUCCESS };
            if (!semaphoreBuilder.build(frameData.semaphore, &result)) {
                LUG_LOG.error("Gui::initFrameData: Can't create semaphore: {}", result);
                return false;
            }
        }

        // Build fence
        {
            API::Builder::Fence fenceBuilder(device);
            fenceBuilder.setFlags(VK_FENCE_CREATE_SIGNALED_BIT); // Signaled state

            VkResult result{ VK_SUCCESS };
            if (!fenceBuilder.build(frameData.fence, &result)) {
                LUG_LOG.error("Gui::initFrameData: Can't create fence: {}", result);
                return false;
            }
        }
    }

    return true;
}

} // Vulkan
} // Graphics
} // lug
