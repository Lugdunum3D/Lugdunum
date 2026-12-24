#include <lug/Graphics/Vulkan/Render/Technique/Forward.hpp>

#include <algorithm>

#include <lug/Config.hpp>
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DescriptorSetLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Framebuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/GraphicsPipeline.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Image.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Builder/PipelineLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/RenderPass.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Semaphore.hpp>
#include <lug/Graphics/Vulkan/Render/BloomPass.hpp>
#include <lug/Graphics/Vulkan/Render/Material.hpp>
#include <lug/Graphics/Vulkan/Render/Mesh.hpp>
#include <lug/Graphics/Vulkan/Render/Queue.hpp>
#include <lug/Graphics/Vulkan/Render/SkyBox.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/Math/Geometry/Transform.hpp>
#include <lug/Math/Matrix.hpp>
#include <lug/Math/Vector.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace Technique {

std::unique_ptr<BufferPool::Bloom> Forward::_bloomBufferPool = nullptr;
std::unique_ptr<BufferPool::Camera> Forward::_cameraBufferPool = nullptr;
std::unique_ptr<BufferPool::Light> Forward::_lightBufferPool = nullptr;
std::unique_ptr<BufferPool::Material> Forward::_materialBufferPool = nullptr;

std::unique_ptr<DescriptorSetPool::Camera> Forward::_cameraDescriptorSetPool = nullptr;
std::unique_ptr<DescriptorSetPool::Light> Forward::_lightDescriptorSetPool = nullptr;
std::unique_ptr<DescriptorSetPool::Material> Forward::_materialDescriptorSetPool = nullptr;
std::unique_ptr<DescriptorSetPool::MaterialTextures> Forward::_materialTexturesDescriptorSetPool = nullptr;
std::unique_ptr<DescriptorSetPool::SkyBox> Forward::_skyBoxDescriptorSetPool = nullptr;

uint32_t Forward::_forwardCount = 0;

Forward::Forward(Renderer& renderer, Render::View& renderView) : Technique(renderer, renderView) {
    ++_forwardCount;
    _bloomPass = std::make_unique<BloomPass>(_renderer, *static_cast<lug::Graphics::Vulkan::Render::Window*>(renderer.getWindow()), *this);
}

Forward::~Forward() {
    destroy();
}

bool Forward::render(
    const Render::Queue& renderQueue,
    const API::Semaphore& imageReadySemaphore,
    const API::Semaphore& drawCompleteSemaphore,
    uint32_t currentImageIndex
) {
    FrameData& frameData = _framesData[currentImageIndex];

    frameData.transferFence.wait();
    frameData.transferFence.reset();

    if (!frameData.transferCmdBuffer.reset() || !frameData.transferCmdBuffer.begin()) {
        return false;
    }

    // Get the new (or old) bloom buffer
    {
        const BufferPool::SubBuffer* bloomBuffer = _bloomBufferPool->allocate(frameData.transferCmdBuffer, _renderer.getBlurThreshold(), _renderer.isBloomDirty());

        if (!bloomBuffer) {
            LUG_LOG.error("Forward::render: Can't allocate bloom buffer");
            return false;
        }

        _bloomBufferPool->free(frameData.bloomBuffer);
        frameData.bloomBuffer = bloomBuffer;
    }

    // Get the new (or old) camera buffer
    {
        const BufferPool::SubBuffer* cameraBuffer = _cameraBufferPool->allocate(frameData.transferCmdBuffer, *_renderView.getCamera());

        if (!cameraBuffer) {
            LUG_LOG.error("Forward::render: Can't allocate camera buffer");
            return false;
        }

        _cameraBufferPool->free(frameData.cameraBuffer);
        frameData.cameraBuffer = cameraBuffer;
    }

    frameData.renderFence.wait();
    frameData.renderFence.reset();

    if (!frameData.renderCmdBuffer.reset() || !frameData.renderCmdBuffer.begin()) {
        return false;
    }

    auto basePipelineId = Pipeline::getModelBaseId();

    // Rebuild the base pipeline id using the antialiasing (to make it compatible)
    {
        auto extraPart = basePipelineId.getModelExtraPart();
        extraPart.antialiasing = static_cast<uint32_t>(frameData.framebuffer.antialiasing);

        basePipelineId = Pipeline::Id::createModel(basePipelineId.getModelPrimitivePart(), basePipelineId.getModelMaterialPart(), extraPart);
    }

    // Begin of the render pass
    {
        // All the pipelines have the same renderPass
        const API::RenderPass* renderPass = _renderer.getPipeline(basePipelineId)->getPipelineAPI().getRenderPass();

        API::CommandBuffer::CmdBeginRenderPass beginRenderPass{
            /* beginRenderPass.framebuffer  */ frameData.framebuffer.framebuffer,
            /* beginRenderPass.renderArea   */ {},
            /* beginRenderPass.clearValues  */ {}
        };

        const auto& viewport = _renderView.getViewport();
        if (frameData.framebuffer.antialiasing == Renderer::Antialiasing::NoAA) {
            beginRenderPass.renderArea.offset = {
                static_cast<int32_t>(viewport.offset.x),
                static_cast<int32_t>(viewport.offset.y)
            };
        }
        else {
            beginRenderPass.renderArea.offset = {0, 0};
        }
        beginRenderPass.renderArea.extent = {static_cast<uint32_t>(viewport.extent.width), static_cast<uint32_t>(viewport.extent.height)};

        const auto& clearColor = _renderView.getClearColor();
        beginRenderPass.clearValues.resize(4);
        beginRenderPass.clearValues[0].color = {{clearColor.r(), clearColor.g(), clearColor.b(), 1.0f}};
        beginRenderPass.clearValues[1].color = {{clearColor.r(), clearColor.g(), clearColor.b(), 1.0f}};
        beginRenderPass.clearValues[2].color = {{0.0f, 0.0f, 0.0f, 0.0f}};
        beginRenderPass.clearValues[3].depthStencil = {1.0f, 0};

        frameData.renderCmdBuffer.beginRenderPass(*renderPass, beginRenderPass);

        const VkViewport vkViewport{
            /* vkViewport.x         */ static_cast<float>(beginRenderPass.renderArea.offset.x),
            /* vkViewport.y         */ static_cast<float>(beginRenderPass.renderArea.offset.y),
            /* vkViewport.width     */ viewport.extent.width,
            /* vkViewport.height    */ viewport.extent.height,
            /* vkViewport.minDepth  */ viewport.minDepth,
            /* vkViewport.maxDepth  */ viewport.maxDepth,
        };

        const VkRect2D scissor{
            /* scissor.offset */ {
               static_cast<int32_t>(_renderView.getScissor().offset.x),
               static_cast<int32_t>(_renderView.getScissor().offset.y)
            },
            /* scissor.extent */ {
               static_cast<uint32_t>(_renderView.getScissor().extent.width),
               static_cast<uint32_t>(_renderView.getScissor().extent.height)
            }
        };

        frameData.renderCmdBuffer.setViewport({vkViewport});
        frameData.renderCmdBuffer.setScissor({scissor});
    }

    // Get the new (or old) camera descriptor set
    {
        const DescriptorSetPool::DescriptorSet* cameraDescriptorSet = _cameraDescriptorSetPool->allocate(*frameData.cameraBuffer, *frameData.bloomBuffer);

        if (!cameraDescriptorSet) {
            LUG_LOG.error("Forward::render: Can't allocate camera descriptor set");
            return false;
        }

        _cameraDescriptorSetPool->free(frameData.cameraDescriptorSet);
        frameData.cameraDescriptorSet = cameraDescriptorSet;
    }

    // Bind descriptor set of the camera
    {
        const API::CommandBuffer::CmdBindDescriptors cameraBind{
            /* cameraBind.pipelineLayout    */ *_renderer.getPipeline(basePipelineId)->getPipelineAPI().getLayout(),
            /* cameraBind.pipelineBindPoint  */ VK_PIPELINE_BIND_POINT_GRAPHICS,
            /* cameraBind.firstSet           */ 0,
            /* cameraBind.descriptorSets     */ {&frameData.cameraDescriptorSet->getDescriptorSet()},
            /* cameraBind.dynamicOffsets     */ {frameData.cameraBuffer->getOffset(), frameData.bloomBuffer->getOffset()},
        };

        frameData.renderCmdBuffer.bindDescriptorSets(cameraBind);
    }

    // Temporary array of light and material buffers use to render this frame
    // they will replace frameData.lightBuffers and frameData.materialBuffers atfer the rendering
    std::vector<const BufferPool::SubBuffer*> lightBuffers;
    std::vector<const BufferPool::SubBuffer*> materialBuffers;

    // Temporary array of light and material descriptor sets use to render this frame
    // they will replace frameData.lightDescriptorSets and frameData.materialDescriptorSets atfer the rendering
    std::vector<const DescriptorSetPool::DescriptorSet*> lightDescriptorSets;
    std::vector<const DescriptorSetPool::DescriptorSet*> materialDescriptorSets;
    std::vector<const DescriptorSetPool::DescriptorSet*> materialTexturesDescriptorSets;

    // Bind a default pipeline for the rendering
    frameData.renderCmdBuffer.bindPipeline(_renderer.getPipeline(basePipelineId)->getPipelineAPI());

    // Render objects
    {
        // Blend constants are used as dst blend factor
        // We set them to 0 so that there is no blending
        {
            const float blendConstants[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            frameData.renderCmdBuffer.setBlendConstants(blendConstants);
        }

        auto& lights = renderQueue.getLights();
        for (uint32_t i = 0; i < renderQueue.getLightsCount(); i += 50) {
            // Get the new (or old) light buffer
            const BufferPool::SubBuffer* lightBuffer = _lightBufferPool->allocate(
                currentImageIndex,
                frameData.transferCmdBuffer,
                {lights.begin() + i, i + 50 > renderQueue.getLightsCount() ? lights.begin() + renderQueue.getLightsCount() : lights.begin() + i + 50}
            );
            lightBuffers.push_back(lightBuffer);

            if (!lightBuffer) {
                LUG_LOG.error("Forward::render: Can't allocate light buffer");
                return false;
            }

            // Get the new (or old) light descriptor set
            const DescriptorSetPool::DescriptorSet* lightDescriptorSet = _lightDescriptorSetPool->allocate(*lightBuffer);
            lightDescriptorSets.push_back(lightDescriptorSet);

            if (!lightDescriptorSet) {
                LUG_LOG.error("Forward::render: Can't allocate light descriptor set");
                return false;
            }

            // Bind descriptor set of the light
            {
                const API::CommandBuffer::CmdBindDescriptors lightBind{
                    /* lightBind.pipelineLayout     */ *_renderer.getPipeline(basePipelineId)->getPipelineAPI().getLayout(),
                    /* lightBind.pipelineBindPoint  */ VK_PIPELINE_BIND_POINT_GRAPHICS,
                    /* lightBind.firstSet           */ 1,
                    /* lightBind.descriptorSets     */ {&lightDescriptorSet->getDescriptorSet()},
                    /* lightBind.dynamicOffsets     */ {lightBuffer->getOffset()},
                };

                frameData.renderCmdBuffer.bindDescriptorSets(lightBind);
            }

            // After the first batch of lights we need to re-enable the blend
            if (i == 50) {
                const float blendConstants[4] = {1.0f, 1.0f, 1.0f, 1.0f};
                frameData.renderCmdBuffer.setBlendConstants(blendConstants);
            }

            for (const auto it : renderQueue.getPrimitiveSets()) {
                // Bind pipeline
                Resource::SharedPtr<Render::Pipeline> pipeline = _renderer.getPipeline(it.first);
                frameData.renderCmdBuffer.bindPipeline(pipeline->getPipelineAPI());

                // Display primitive set by primitive set
                for (const auto primitiveSetInstance : it.second) {
                    auto& node = *primitiveSetInstance.node;
                    const auto& primitiveSet = *primitiveSetInstance.primitiveSet;
                    auto& material = *primitiveSetInstance.material;

                    const Math::Mat4x4f pushConstants[] = {
                        node.getTransform()
                    };

                    const API::CommandBuffer::CmdPushConstants cmdPushConstants{
                        /* cmdPushConstants.layout      */ static_cast<VkPipelineLayout>(*pipeline->getPipelineAPI().getLayout()),
                        /* cmdPushConstants.stageFlags  */ VK_SHADER_STAGE_VERTEX_BIT,
                        /* cmdPushConstants.offset      */ 0,
                        /* cmdPushConstants.size        */ sizeof(pushConstants),
                        /* cmdPushConstants.values      */ pushConstants
                    };
                    frameData.renderCmdBuffer.pushConstants(cmdPushConstants);

                    // Get the new (or old) material buffer
                    const BufferPool::SubBuffer* materialBuffer = _materialBufferPool->allocate(frameData.transferCmdBuffer, material);
                    materialBuffers.push_back(materialBuffer);

                    if (!materialBuffer) {
                        LUG_LOG.error("Forward::render: Can't allocate material buffer");
                        return false;
                    }

                    // Get the new (or old) material descriptor set
                    const DescriptorSetPool::DescriptorSet* materialDescriptorSet = _materialDescriptorSetPool->allocate(*materialBuffer);
                    materialDescriptorSets.push_back(materialDescriptorSet);

                    if (!materialDescriptorSet) {
                        LUG_LOG.error("Forward::render: Can't allocate material descriptor set");
                        return false;
                    }

                    std::vector<const API::DescriptorSet*> materialDescriptorSetsBind{&materialDescriptorSet->getDescriptorSet()};

                    if (pipeline->getPipelineAPI().getLayout()->getDescriptorSetLayouts().size() > 3) {
                        // Get the new (or old) material descriptor set
                        const DescriptorSetPool::DescriptorSet* materialTexturesDescriptorSet = _materialTexturesDescriptorSetPool->allocate(
                            pipeline->getPipelineAPI(),
                            [&material]() {
                                std::vector<const ::lug::Graphics::Vulkan::Render::Texture*> textures;

                                if (material.getPipelineId().baseColorInfo != 0b11) {
                                    textures.push_back(static_cast<const ::lug::Graphics::Vulkan::Render::Texture*>(material.getBaseColorTexture().texture.get()));
                                }

                                if (material.getPipelineId().metallicRoughnessInfo != 0b11) {
                                    textures.push_back(static_cast<const ::lug::Graphics::Vulkan::Render::Texture*>(material.getMetallicRoughnessTexture().texture.get()));
                                }

                                if (material.getPipelineId().normalInfo != 0b11) {
                                    textures.push_back(static_cast<const ::lug::Graphics::Vulkan::Render::Texture*>(material.getNormalTexture().texture.get()));
                                }

                                if (material.getPipelineId().occlusionInfo != 0b11) {
                                    textures.push_back(static_cast<const ::lug::Graphics::Vulkan::Render::Texture*>(material.getOcclusionTexture().texture.get()));
                                }

                                if (material.getPipelineId().emissiveInfo != 0b11) {
                                    textures.push_back(static_cast<const ::lug::Graphics::Vulkan::Render::Texture*>(material.getEmissiveTexture().texture.get()));
                                }

                                if (material.getIrradianceMap() && material.getIrradianceMap()->getEnvironnementTexture()) {
                                    textures.push_back(static_cast<const ::lug::Graphics::Vulkan::Render::Texture*>(material.getIrradianceMap()->getEnvironnementTexture().get()));
                                }

                                if (material.getPrefilteredMap() && material.getPrefilteredMap()->getEnvironnementTexture()) {
                                    textures.push_back(static_cast<const ::lug::Graphics::Vulkan::Render::Texture*>(Render::SkyBox::getBrdfLut().get()));
                                    textures.push_back(static_cast<const ::lug::Graphics::Vulkan::Render::Texture*>(material.getPrefilteredMap()->getEnvironnementTexture().get()));
                                }

                                return textures;
                            }()
                        );

                        if (!materialTexturesDescriptorSet) {
                            LUG_LOG.error("Forward::render: Can't allocate material textures descriptor set");
                            return false;
                        }

                        materialTexturesDescriptorSets.push_back(materialTexturesDescriptorSet);
                        materialDescriptorSetsBind.push_back(&materialTexturesDescriptorSet->getDescriptorSet());
                    }

                    // Bind descriptor set of the material
                    {
                        const API::CommandBuffer::CmdBindDescriptors materialBind{
                            /* materialBind.pipelineLayout     */ *pipeline->getPipelineAPI().getLayout(),
                            /* materialBind.pipelineBindPoint  */ VK_PIPELINE_BIND_POINT_GRAPHICS,
                            /* materialBind.firstSet           */ 2,
                            /* materialBind.descriptorSets     */ materialDescriptorSetsBind,
                            /* materialBind.dynamicOffsets     */ {materialBuffer->getOffset()},
                        };

                        frameData.renderCmdBuffer.bindDescriptorSets(materialBind);
                    }


                    if (!primitiveSet.position || !primitiveSet.normal) {
                        LUG_LOG.warn("Forward::render: Mesh should have positions and normals data");
                        continue;
                    }

                    std::vector<const API::Buffer*> vertexBuffers{
                        static_cast<API::Buffer*>(primitiveSet.position->_data),
                        static_cast<API::Buffer*>(primitiveSet.normal->_data)
                    };

                    if (primitiveSet.tangent) {
                        vertexBuffers.push_back(static_cast<API::Buffer*>(primitiveSet.tangent->_data));
                    }

                    for (const auto& texCoord: primitiveSet.texCoords) {
                        vertexBuffers.push_back(static_cast<API::Buffer*>(texCoord->_data));
                    }

                    for (const auto& color: primitiveSet.colors) {
                        vertexBuffers.push_back(static_cast<API::Buffer*>(color->_data));
                    }

                    const std::vector<VkDeviceSize> offsets(vertexBuffers.size());
                    frameData.renderCmdBuffer.bindVertexBuffers(vertexBuffers, offsets);

                    if (primitiveSet.indices) {
                        API::Buffer* indicesBuffer = static_cast<API::Buffer*>(primitiveSet.indices->_data);

                        if (primitiveSet.indices->buffer.size / primitiveSet.indices->buffer.elementsCount == 4) {
                            frameData.renderCmdBuffer.bindIndexBuffer(*indicesBuffer, VK_INDEX_TYPE_UINT32);
                        } else {
                            frameData.renderCmdBuffer.bindIndexBuffer(*indicesBuffer, VK_INDEX_TYPE_UINT16);
                        }

                        const API::CommandBuffer::CmdDrawIndexed cmdDrawIndexed {
                            /* cmdDrawIndexed.indexCount    */ primitiveSet.indices->buffer.elementsCount,
                            /* cmdDrawIndexed.instanceCount */ 1,
                        };

                        frameData.renderCmdBuffer.drawIndexed(cmdDrawIndexed);
                    } else {
                        const API::CommandBuffer::CmdDraw cmdDraw {
                            /* cmdDrawIndexed.vertexCount   */ primitiveSet.position->buffer.elementsCount,
                            /* cmdDrawIndexed.instanceCount */ 1,
                        };

                        frameData.renderCmdBuffer.draw(cmdDraw);
                    }
                }
            }
        }
    }

    // Render skybox
    {
        Resource::SharedPtr<Render::SkyBox> skyBox = renderQueue.getSkyBox();

        if (skyBox && skyBox->getBackgroundTexture()) {
            Pipeline::Id pipelineId = Pipeline::getSkyboxBaseId();

            {
                Pipeline::Id::Skybox::ExtraPart extraPart;
                extraPart.antialiasing = static_cast<uint32_t>(_renderer.getAntialiasing());

                pipelineId = Pipeline::Id::createSkybox(extraPart);
            }

            const auto& pipeline = _renderer.getPipeline(pipelineId);

            Resource::SharedPtr<Render::Texture> skyBoxTexture =  Resource::SharedPtr<Render::Texture>::cast(skyBox->getBackgroundTexture());
            // Get the new (or old) skyBox descriptor set
            {
                const DescriptorSetPool::DescriptorSet* skyBoxDescriptorSet = _skyBoxDescriptorSetPool->allocate(skyBoxTexture.get());

                if (!skyBoxDescriptorSet) {
                    LUG_LOG.error("Forward::render: Can't allocate skyBox descriptor set");
                    return false;
                }

                _skyBoxDescriptorSetPool->free(frameData.skyBoxDescriptorSet);
                frameData.skyBoxDescriptorSet = skyBoxDescriptorSet;
            }

            // Rebind set 0 because the skybox and model layouts have different push constant ranges.
            {
                const API::CommandBuffer::CmdBindDescriptors skyBoxBind{
                    /* skyBoxBind.pipelineLayout     */ *pipeline->getPipelineAPI().getLayout(),
                    /* skyBoxBind.pipelineBindPoint  */ VK_PIPELINE_BIND_POINT_GRAPHICS,
                    /* skyBoxBind.firstSet           */ 0,
                    /* skyBoxBind.descriptorSets     */ {
                        &frameData.cameraDescriptorSet->getDescriptorSet(),
                        &frameData.skyBoxDescriptorSet->getDescriptorSet()
                    },
                    /* skyBoxBind.dynamicOffsets     */ {
                        frameData.cameraBuffer->getOffset(),
                        frameData.bloomBuffer->getOffset()
                    },
                };

                frameData.renderCmdBuffer.bindDescriptorSets(skyBoxBind);
            }

            frameData.renderCmdBuffer.bindPipeline(pipeline->getPipelineAPI());

            auto& primitiveSet = SkyBox::getMesh()->getPrimitiveSets()[0];

            frameData.renderCmdBuffer.bindVertexBuffers(
                {static_cast<API::Buffer*>(primitiveSet.position->_data)},
                {0}
            );

            API::Buffer* indicesBuffer = static_cast<API::Buffer*>(primitiveSet.indices->_data);
            frameData.renderCmdBuffer.bindIndexBuffer(*indicesBuffer, VK_INDEX_TYPE_UINT16);
            const API::CommandBuffer::CmdDrawIndexed cmdDrawIndexed {
                /* cmdDrawIndexed.indexCount    */ primitiveSet.indices->buffer.elementsCount,
                /* cmdDrawIndexed.instanceCount */ 1,
            };

            frameData.renderCmdBuffer.drawIndexed(cmdDrawIndexed);
        }
    }

    // Free and replace previous lightBuffers
    {
        for (const auto& subBuffer : frameData.lightBuffers) {
            _lightBufferPool->free(subBuffer);
        }

        frameData.lightBuffers = lightBuffers;
    }

    // Free and replace previous materialBuffers
    {
        for (const auto& subBuffer : frameData.materialBuffers) {
            _materialBufferPool->free(subBuffer);
        }

        frameData.materialBuffers = materialBuffers;
    }

    // Free and replace previous lightDescriptorSets
    {
        for (const auto& descriptorSet : frameData.lightDescriptorSets) {
            _lightDescriptorSetPool->free(descriptorSet);
        }

        frameData.lightDescriptorSets = lightDescriptorSets;
    }

    // Free and replace previous materialDescriptorSets
    {
        for (const auto& descriptorSet : frameData.materialDescriptorSets) {
            _materialDescriptorSetPool->free(descriptorSet);
        }

        frameData.materialDescriptorSets = materialDescriptorSets;
    }

    // Free and replace previous materialTexturesDescriptorSets
    {
        for (const auto& descriptorSet : frameData.materialTexturesDescriptorSets) {
            _materialTexturesDescriptorSetPool->free(descriptorSet);
        }

        frameData.materialTexturesDescriptorSets = materialTexturesDescriptorSets;
    }

    // End of the render pass
    frameData.renderCmdBuffer.endRenderPass();

    VkPipelineStageFlags imageReadyStages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    // Resolve the image if antialiasing is enabled
    if (frameData.framebuffer.antialiasing != Renderer::Antialiasing::NoAA) {
        const auto& viewport = _renderView.getViewport();

        imageReadyStages |= VK_PIPELINE_STAGE_TRANSFER_BIT;
        const VkImageResolve imageResolve = {
            {
                VK_IMAGE_ASPECT_COLOR_BIT,
                0,
                0,
                1
            },
            {
                0,
                0,
                0
            },
            {
                VK_IMAGE_ASPECT_COLOR_BIT,
                0,
                0,
                1
            },
            {
                static_cast<int32_t>(viewport.offset.x),
                static_cast<int32_t>(viewport.offset.y),
                0
            },
            {
                static_cast<uint32_t>(viewport.extent.width),
                static_cast<uint32_t>(viewport.extent.height),
                1
            }
        };

        const auto& fb = frameData.framebuffer;
        struct ResolvePair {
            const API::Image* src;
            const API::Image* dst;
        };
        const ResolvePair resolves[] = {
            {&fb.skyboxImage.image, fb.swapchainImageView->getImage()},
            {&fb.sceneImage.image, &fb.sampledSceneImage.image},
            {&fb.glowImage.image, &fb.sampledGlowImage.image}
        };

        // Resolve reads the multisampled attachments and writes the single-sample images.
        API::CommandBuffer::CmdPipelineBarrier beforeResolve{};
        API::CommandBuffer::CmdPipelineBarrier afterResolve{};
        const auto transition = [&](const API::Image* image, VkImageLayout layout, VkAccessFlags access) {
            API::CommandBuffer::CmdPipelineBarrier::ImageMemoryBarrier barrier{};
            barrier.image = image;
            barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            barrier.newLayout = layout;
            barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = access;
            beforeResolve.imageMemoryBarriers.push_back(barrier);

            // Restore the layouts expected by the bloom, HDR and presentation passes.
            barrier.oldLayout = layout;
            barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            barrier.srcAccessMask = access;
            barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            afterResolve.imageMemoryBarriers.push_back(barrier);
        };

        for (const auto& pair : resolves) {
            transition(pair.src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT);
            transition(pair.dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT);
        }

        const VkPipelineStageFlags attachmentAndTransfer =
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
        frameData.renderCmdBuffer.pipelineBarrier(beforeResolve, 0, attachmentAndTransfer, VK_PIPELINE_STAGE_TRANSFER_BIT);

        for (const auto& pair : resolves) {
            vkCmdResolveImage(
                static_cast<VkCommandBuffer>(frameData.renderCmdBuffer),
                static_cast<VkImage>(*pair.src), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                static_cast<VkImage>(*pair.dst), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                1, &imageResolve
            );
        }

        frameData.renderCmdBuffer.pipelineBarrier(afterResolve, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    }

    if (!frameData.renderCmdBuffer.end() || !frameData.transferCmdBuffer.end()) {
        return false;
    }

    if (!_transferQueue->submit(
        frameData.transferCmdBuffer,
        {static_cast<VkSemaphore>(frameData.transferSemaphore)},
        {},
        {},
        static_cast<VkFence>(frameData.transferFence)
    ) || !_graphicsQueue->submit(
        frameData.renderCmdBuffer,
        {static_cast<VkSemaphore>(frameData.drawPassCompleteSemaphore)},
        {static_cast<VkSemaphore>(frameData.transferSemaphore), static_cast<VkSemaphore>(imageReadySemaphore)},
        {VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, imageReadyStages},
        static_cast<VkFence>(frameData.renderFence)
    )) {
        LUG_LOG.error("Forward::render: Failed draw pass");
        return false;
    }

    std::vector<VkSemaphore> waitSemaphores {static_cast<VkSemaphore>(frameData.drawPassCompleteSemaphore)};
    std::vector<VkSemaphore> signalSemaphores {static_cast<VkSemaphore>(drawCompleteSemaphore)};
    if (_renderer.isBloomEnabled()) {
        if (!_bloomPass->endFrame(signalSemaphores, waitSemaphores, currentImageIndex)) {
            return false;
        }
    }
    else {
        if (!_bloomPass->renderHdr(
            getSceneOffscreenImage(currentImageIndex),
            getSceneOffscreenImageView(currentImageIndex),
            signalSemaphores,
            waitSemaphores,
            currentImageIndex)
        ) {
            return false;
        }
    }

    return true;
}

bool Forward::init(const std::vector<API::ImageView>& imageViews) {
    VkResult result{VK_SUCCESS};

    // Init graphics queue
    {
        _graphicsQueue = _renderer.getDevice().getQueue("queue_graphics");
        if (!_graphicsQueue) {
            LUG_LOG.error("Forward::init: Can't find queue with name queue_graphics");
            return false;
        }

        API::Builder::CommandPool commandPoolBuilder(_renderer.getDevice(), *_graphicsQueue->getQueueFamily());
        if (!commandPoolBuilder.build(_graphicsCommandPool, &result)) {
            LUG_LOG.error("Forward::init: Can't create the graphics command pool: {}", result);
            return false;
        }
    }

    // Init transfer queue
    {
        _transferQueue = _renderer.getDevice().getQueue("queue_transfer");
        if (!_transferQueue) {
            LUG_LOG.error("Forward::init: Can't find queue with name queue_transfer");
            return false;
        }

        API::Builder::CommandPool commandPoolBuilder(_renderer.getDevice(), *_transferQueue->getQueueFamily());
        if (!commandPoolBuilder.build(_transferCommandPool, &result)) {
            LUG_LOG.error("Forward::init: Can't create the transfer command pool: {}", result);
            return false;
        }
    }

    API::Builder::Fence fenceBuilder(_renderer.getDevice());
    fenceBuilder.setFlags(VK_FENCE_CREATE_SIGNALED_BIT); // Signaled state

    API::Builder::CommandBuffer graphicsCommandBufferBuilder(_renderer.getDevice(), _graphicsCommandPool);
    graphicsCommandBufferBuilder.setLevel(VK_COMMAND_BUFFER_LEVEL_PRIMARY);

    API::Builder::CommandBuffer transferCommandBufferBuilder(_renderer.getDevice(), _transferCommandPool);
    transferCommandBufferBuilder.setLevel(VK_COMMAND_BUFFER_LEVEL_PRIMARY);

    API::Builder::Semaphore semaphoreBuilder(_renderer.getDevice());

    _framesData.resize(imageViews.size());
    for (uint32_t i = 0; i < _framesData.size(); ++i) {
        // Create the render fence
        if (!fenceBuilder.build(_framesData[i].renderFence, &result)) {
            LUG_LOG.error("Forward::init: Can't create render fence: {}", result);
            return false;
        }

        // Create the transfer fence
        if (!fenceBuilder.build(_framesData[i].transferFence, &result)) {
            LUG_LOG.error("Forward::init: Can't create transfer fence: {}", result);
            return false;
        }

        // Create the render command buffer
        if (!graphicsCommandBufferBuilder.build(_framesData[i].renderCmdBuffer, &result)) {
            LUG_LOG.error("Forward::init: Can't create the render command buffer: {}", result);
            return false;
        }

        // Create the transfer command buffer
        if (!transferCommandBufferBuilder.build(_framesData[i].transferCmdBuffer, &result)) {
            LUG_LOG.error("Forward::init: Can't create the transfer command buffer: {}", result);
            return false;
        }

        if (!semaphoreBuilder.build(_framesData[i].transferSemaphore, &result) ||
            !semaphoreBuilder.build(_framesData[i].drawPassCompleteSemaphore, &result)) {
            LUG_LOG.error("Forward::init: Can't create the transfer semaphore: {}", result);
            return false;
        }
    }

    if (!_bloomBufferPool) {
        _bloomBufferPool = std::make_unique<BufferPool::Bloom>(_renderer);
    }

    if (!_cameraBufferPool) {
        _cameraBufferPool = std::make_unique<BufferPool::Camera>(_renderer);
    }

    if (!_lightBufferPool) {
        _lightBufferPool = std::make_unique<BufferPool::Light>(_renderer);
    }

    if (!_materialBufferPool) {
        _materialBufferPool = std::make_unique<BufferPool::Material>(_renderer);
    }

    if (!_cameraDescriptorSetPool) {
        _cameraDescriptorSetPool = std::make_unique<DescriptorSetPool::Camera>(_renderer);
        if (!_cameraDescriptorSetPool->init()) {
            return false;
        }
    }

    if (!_lightDescriptorSetPool) {
        _lightDescriptorSetPool = std::make_unique<DescriptorSetPool::Light>(_renderer);
        if (!_lightDescriptorSetPool->init()) {
            return false;
        }
    }

    if (!_materialDescriptorSetPool) {
        _materialDescriptorSetPool = std::make_unique<DescriptorSetPool::Material>(_renderer);
        if (!_materialDescriptorSetPool->init()) {
            return false;
        }
    }

    if (!_materialTexturesDescriptorSetPool) {
        _materialTexturesDescriptorSetPool = std::make_unique<DescriptorSetPool::MaterialTextures>(_renderer);
        if (!_materialTexturesDescriptorSetPool->init()) {
            return false;
        }
    }

    if (!_skyBoxDescriptorSetPool) {
        _skyBoxDescriptorSetPool = std::make_unique<DescriptorSetPool::SkyBox>(_renderer);
        if (!_skyBoxDescriptorSetPool->init()) {
            return false;
        }
    }

    return _bloomPass->init() && initFrameDatas(imageViews);
}

void Forward::destroy() {
    --_forwardCount;

    _graphicsQueue->waitIdle();
    _transferQueue->waitIdle();

    for (auto& frameData : _framesData) {
        _bloomBufferPool->free(frameData.bloomBuffer);

        _cameraBufferPool->free(frameData.cameraBuffer);

        for (const auto& subBuffer : frameData.lightBuffers) {
            _lightBufferPool->free(subBuffer);
        }

        for (const auto& subBuffer : frameData.materialBuffers) {
            _lightBufferPool->free(subBuffer);
        }

        _cameraDescriptorSetPool->free(frameData.cameraDescriptorSet);

        for (const auto& descriptorSet : frameData.lightDescriptorSets) {
            _lightDescriptorSetPool->free(descriptorSet);
        }

        for (const auto& descriptorSet : frameData.materialDescriptorSets) {
            _materialDescriptorSetPool->free(descriptorSet);
        }

        for (const auto& descriptorSet : frameData.materialTexturesDescriptorSets) {
            _materialTexturesDescriptorSetPool->free(descriptorSet);
        }

        _skyBoxDescriptorSetPool->free(frameData.skyBoxDescriptorSet);
    }

    for (unsigned i = 0; i < _framesData.size(); ++i) {
        _framesData[i].framebuffer.depthBuffer.imageView.destroy();
        _framesData[i].framebuffer.depthBuffer.image.destroy();

        _framesData[i].framebuffer.skyboxImage.imageView.destroy();
        _framesData[i].framebuffer.skyboxImage.image.destroy();
        _framesData[i].framebuffer.sceneImage.imageView.destroy();
        _framesData[i].framebuffer.sceneImage.image.destroy();
        _framesData[i].framebuffer.glowImage.imageView.destroy();
        _framesData[i].framebuffer.glowImage.image.destroy();

        _framesData[i].framebuffer.memory.destroy();

        _framesData[i].framebuffer.framebuffer.destroy();
    }

    _framesData.clear();

    if (_forwardCount == 0) {
        _bloomBufferPool.reset();
        _cameraBufferPool.reset();
        _lightBufferPool.reset();
        _materialBufferPool.reset();

        _cameraDescriptorSetPool.reset();
        _lightDescriptorSetPool.reset();
        _materialDescriptorSetPool.reset();
        _materialTexturesDescriptorSetPool.reset();
        _skyBoxDescriptorSetPool.reset();
    }

    _graphicsCommandPool.destroy();
    _transferCommandPool.destroy();

    _bloomPass->destroy();
}

bool Forward::setSwapchainImageViews(const std::vector<API::ImageView>& imageViews) {
    for (uint32_t i = 0; i < imageViews.size(); ++i) {
        _framesData[i].framebuffer.swapchainImageView = &imageViews[i];
    }

    return true;
}

bool Forward::initFrameDatas(const std::vector<API::ImageView>& imageViews) {
    _framesData.resize(imageViews.size());

    for (uint32_t i = 0; i < imageViews.size(); ++i) {
        if (!initFramedata(i, imageViews[i])) {
            return false;
        }
    }

    return _bloomPass->initBlurPass() && _bloomPass->buildEndCommandBuffer();
}

bool Forward::initFramedata(uint32_t nb, const API::ImageView& swapchainImageView) {
    auto& frameData = _framesData[nb];
    const auto& viewport = _renderView.getViewport();

    frameData.framebuffer.swapchainImageView = &swapchainImageView;

    // We don't need to init / re-init the images if we already have them with the good resolution and aliasing
    // and if the render view isn't dirty for this frame
    if (!_renderView.isDirty(nb)
        && frameData.framebuffer.antialiasing == _renderer.getAntialiasing()
        && static_cast<VkImage>(frameData.framebuffer.depthBuffer.image)
        && frameData.framebuffer.depthBuffer.image.getExtent().width == viewport.extent.width
        && frameData.framebuffer.depthBuffer.image.getExtent().height == viewport.extent.height
    ) {
        return true;
    }

    _renderView.clearDirty(nb);

    // Destroy everything to build up
    {
        frameData.framebuffer.depthBuffer.imageView.destroy();
        frameData.framebuffer.depthBuffer.image.destroy();

        frameData.framebuffer.skyboxImage.imageView.destroy();
        frameData.framebuffer.skyboxImage.image.destroy();
        frameData.framebuffer.sceneImage.imageView.destroy();
        frameData.framebuffer.sceneImage.image.destroy();
        frameData.framebuffer.glowImage.imageView.destroy();
        frameData.framebuffer.glowImage.image.destroy();


        frameData.framebuffer.memory.destroy();

        frameData.framebuffer.framebuffer.destroy();
    }

    // Build everything
    frameData.framebuffer.antialiasing = _renderer.getAntialiasing();

    // Build images
    {
        const VkSampleCountFlagBits nbSamples = [](Renderer::Antialiasing antialiasing) {
            switch (antialiasing) {
                case Renderer::Antialiasing::MSAA2X:
                    return VK_SAMPLE_COUNT_2_BIT;
                case Renderer::Antialiasing::MSAA4X:
                    return VK_SAMPLE_COUNT_4_BIT;
                case Renderer::Antialiasing::MSAA8X:
                    return VK_SAMPLE_COUNT_8_BIT;
                case Renderer::Antialiasing::MSAA16X:
                    return VK_SAMPLE_COUNT_16_BIT;
                default:
                    return VK_SAMPLE_COUNT_1_BIT;
            };
        }(frameData.framebuffer.antialiasing);

        API::Builder::DeviceMemory deviceMemoryBuilder(_renderer.getDevice());
        deviceMemoryBuilder.setMemoryFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

        // Create render image
        {
            API::Builder::Image imageBuilder(_renderer.getDevice());

            imageBuilder.setUsage(VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
            //imageBuilder.setPreferedFormats({VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT});
            imageBuilder.setPreferedFormats({_renderer.getRenderWindow()->getSwapchain().getFormat().format}); // TODO: Render in HDR
            imageBuilder.setFeatureFlags(VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT);
            imageBuilder.setSampleCount(nbSamples);

            // Build at the size of the render view
            imageBuilder.setExtent({
                /* width */ static_cast<uint32_t>(viewport.extent.width),
                /* height */ static_cast<uint32_t>(viewport.extent.height),
                /* depth */ 1
            });

            VkResult result{VK_SUCCESS};
            if (!imageBuilder.build(frameData.framebuffer.skyboxImage.image, &result) ||
                !imageBuilder.build(frameData.framebuffer.sceneImage.image, &result) ||
                !imageBuilder.build(frameData.framebuffer.glowImage.image, &result)) {
                LUG_LOG.error("Forward::initFramedata: Can't create render image: {}", result);
                return false;
            }

            imageBuilder.setSampleCount(VK_SAMPLE_COUNT_1_BIT);
            result = VK_SUCCESS;
            if (!imageBuilder.build(frameData.framebuffer.sampledSkyboxImage.image, &result) ||
                !imageBuilder.build(frameData.framebuffer.sampledSceneImage.image, &result) ||
                !imageBuilder.build(frameData.framebuffer.sampledGlowImage.image, &result)) {
                LUG_LOG.error("Forward::initFramedata: Can't create render image: {}", result);
                return false;
            }
        }

        // Add the render image to the memory
        if (!deviceMemoryBuilder.addImage(frameData.framebuffer.skyboxImage.image) ||
            !deviceMemoryBuilder.addImage(frameData.framebuffer.sceneImage.image) ||
            !deviceMemoryBuilder.addImage(frameData.framebuffer.glowImage.image) ||
            !deviceMemoryBuilder.addImage(frameData.framebuffer.sampledSkyboxImage.image) ||
            !deviceMemoryBuilder.addImage(frameData.framebuffer.sampledSceneImage.image) ||
            !deviceMemoryBuilder.addImage(frameData.framebuffer.sampledGlowImage.image)) {
            LUG_LOG.error("Forward::initFramedata: Can't add image to device memory");
            return false;
        }

        // Create depth buffer image
        {
            API::Builder::Image imageBuilder(_renderer.getDevice());

            imageBuilder.setUsage(VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
            imageBuilder.setPreferedFormats({VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT});
            imageBuilder.setFeatureFlags(VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT);
            imageBuilder.setSampleCount(nbSamples);

            // Build at the size of the render view
            imageBuilder.setExtent({
                /* width */ static_cast<uint32_t>(viewport.extent.width),
                /* height */ static_cast<uint32_t>(viewport.extent.height),
                /* depth */ 1
            });

            VkResult result{VK_SUCCESS};
            if (!imageBuilder.build(frameData.framebuffer.depthBuffer.image, &result)) {
                LUG_LOG.error("Forward::initFramedata: Can't create depth buffer image: {}", result);
                return false;
            }
        }

        // Add the depth buffer image to the memory
        if (!deviceMemoryBuilder.addImage(frameData.framebuffer.depthBuffer.image)) {
            LUG_LOG.error("Forward::initFramedata: Can't add image to device memory");
            return false;
        }

        // Build the memory
        {
            VkResult result{VK_SUCCESS};
            if (!deviceMemoryBuilder.build(frameData.framebuffer.memory, &result)) {
                LUG_LOG.error("Forward::initFramedata: Can't create device memory: {}", result);
                return false;
            }
        }
    }

    // Build image views
    {
        // Create render image view
        {
            // Skybox image
            {
                API::Builder::ImageView imageViewBuilder(_renderer.getDevice(), frameData.framebuffer.skyboxImage.image);

                imageViewBuilder.setFormat(frameData.framebuffer.skyboxImage.image.getFormat());
                imageViewBuilder.setAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT);

                VkResult result{VK_SUCCESS};
                if (!imageViewBuilder.build(frameData.framebuffer.skyboxImage.imageView, &result)) {
                    LUG_LOG.error("Forward::initFramedata: Can't create depth buffer image view: {}", result);
                    return false;
                }
            }

            // Sampled skybox image
            {
                API::Builder::ImageView imageViewBuilder(_renderer.getDevice(), frameData.framebuffer.sampledSkyboxImage.image);

                imageViewBuilder.setFormat(frameData.framebuffer.sampledSkyboxImage.image.getFormat());
                imageViewBuilder.setAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT);

                VkResult result{VK_SUCCESS};
                if (!imageViewBuilder.build(frameData.framebuffer.sampledSkyboxImage.imageView, &result)) {
                    LUG_LOG.error("Forward::initFramedata: Can't create depth buffer image view: {}", result);
                    return false;
                }
            }

            // Scene image
            {
                API::Builder::ImageView imageViewBuilder(_renderer.getDevice(), frameData.framebuffer.sceneImage.image);

                imageViewBuilder.setFormat(frameData.framebuffer.sceneImage.image.getFormat());
                imageViewBuilder.setAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT);

                VkResult result{VK_SUCCESS};
                if (!imageViewBuilder.build(frameData.framebuffer.sceneImage.imageView, &result)) {
                    LUG_LOG.error("Forward::initFramedata: Can't create depth buffer image view: {}", result);
                    return false;
                }
            }

            // Sampled scene image
            {
                API::Builder::ImageView imageViewBuilder(_renderer.getDevice(), frameData.framebuffer.sampledSceneImage.image);

                imageViewBuilder.setFormat(frameData.framebuffer.sampledSceneImage.image.getFormat());
                imageViewBuilder.setAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT);

                VkResult result{VK_SUCCESS};
                if (!imageViewBuilder.build(frameData.framebuffer.sampledSceneImage.imageView, &result)) {
                    LUG_LOG.error("Forward::initFramedata: Can't create depth buffer image view: {}", result);
                    return false;
                }
            }

            // Glow image
            {
                API::Builder::ImageView imageViewBuilder(_renderer.getDevice(), frameData.framebuffer.glowImage.image);

                imageViewBuilder.setFormat(frameData.framebuffer.glowImage.image.getFormat());
                imageViewBuilder.setAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT);

                VkResult result{VK_SUCCESS};
                if (!imageViewBuilder.build(frameData.framebuffer.glowImage.imageView, &result)) {
                    LUG_LOG.error("Forward::initFramedata: Can't create depth buffer image view: {}", result);
                    return false;
                }
            }

            // Sampled glow image
            {
                API::Builder::ImageView imageViewBuilder(_renderer.getDevice(), frameData.framebuffer.sampledGlowImage.image);

                imageViewBuilder.setFormat(frameData.framebuffer.sampledGlowImage.image.getFormat());
                imageViewBuilder.setAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT);

                VkResult result{VK_SUCCESS};
                if (!imageViewBuilder.build(frameData.framebuffer.sampledGlowImage.imageView, &result)) {
                    LUG_LOG.error("Forward::initFramedata: Can't create depth buffer image view: {}", result);
                    return false;
                }
            }
        }

        // Create depth buffer image view
        {
            API::Builder::ImageView imageViewBuilder(_renderer.getDevice(), frameData.framebuffer.depthBuffer.image);

            imageViewBuilder.setFormat(frameData.framebuffer.depthBuffer.image.getFormat());
            imageViewBuilder.setAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT);

            VkResult result{VK_SUCCESS};
            if (!imageViewBuilder.build(frameData.framebuffer.depthBuffer.imageView, &result)) {
                LUG_LOG.error("Forward::initFramedata: Can't create depth buffer image view: {}", result);
                return false;
            }
        }
    }

    // Create fence for queue submit synchronisation
    API::Fence fence;
    {
        VkResult result{VK_SUCCESS};
        API::Builder::Fence fenceBuilder(_renderer.getDevice());

        if (!fenceBuilder.build(fence, &result)) {
            LUG_LOG.error("Window::initOffscreenData: Can't create render fence: {}", result);
            return false;
        }
    }

    // Create command buffer for image layout
    API::CommandBuffer imagesLayoutCmdBuffer;
    {
        API::Builder::CommandBuffer transferCommandBufferBuilder(_renderer.getDevice(), _transferCommandPool);
        transferCommandBufferBuilder.setLevel(VK_COMMAND_BUFFER_LEVEL_PRIMARY);

        // Create the render command buffer
        VkResult result{VK_SUCCESS};
        if (!transferCommandBufferBuilder.build(imagesLayoutCmdBuffer, &result)) {
            LUG_LOG.error("Forward::init: Can't create the render command buffer: {}", result);
            return false;
        }
    }

    // Change images layout
    {
        if (!imagesLayoutCmdBuffer.begin()) {
            LUG_LOG.error("Forward::init: Can't begin the images layout command buffer");
            return false;
        }

        API::CommandBuffer::CmdPipelineBarrier pipelineBarrier{};
        pipelineBarrier.imageMemoryBarriers.resize(1);
        pipelineBarrier.imageMemoryBarriers[0].srcAccessMask = 0;
        pipelineBarrier.imageMemoryBarriers[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        pipelineBarrier.imageMemoryBarriers[0].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        pipelineBarrier.imageMemoryBarriers[0].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        // Skybox image
        pipelineBarrier.imageMemoryBarriers[0].image = &_framesData[nb].framebuffer.sampledSkyboxImage.image;
        imagesLayoutCmdBuffer.pipelineBarrier(pipelineBarrier, VK_DEPENDENCY_BY_REGION_BIT);

        // Scene image
        pipelineBarrier.imageMemoryBarriers[0].image = &_framesData[nb].framebuffer.sampledSceneImage.image;
        imagesLayoutCmdBuffer.pipelineBarrier(pipelineBarrier, VK_DEPENDENCY_BY_REGION_BIT);

        // Glow image
        pipelineBarrier.imageMemoryBarriers[0].image = &_framesData[nb].framebuffer.sampledGlowImage.image;
        imagesLayoutCmdBuffer.pipelineBarrier(pipelineBarrier, VK_DEPENDENCY_BY_REGION_BIT);

        if (!imagesLayoutCmdBuffer.end()) {
            LUG_LOG.error("Forward::init: Can't end the images layout command buffer");
            return false;
        }
    }

    // Build the framebuffer
    {
        auto basePipelineId = Pipeline::getModelBaseId();
        auto extraPart = basePipelineId.getModelExtraPart();
        extraPart.antialiasing = static_cast<uint32_t>(frameData.framebuffer.antialiasing);

        const auto& basePipeline = _renderer.getPipeline(Pipeline::Id::createModel(basePipelineId.getModelPrimitivePart(), basePipelineId.getModelMaterialPart(), extraPart));

        if (!basePipeline) {
            return false;
        }

        const API::RenderPass* renderPass = basePipeline->getPipelineAPI().getRenderPass();

        API::Builder::Framebuffer framebufferBuilder(_renderer.getDevice());

        framebufferBuilder.setRenderPass(renderPass);

        if (frameData.framebuffer.antialiasing != Renderer::Antialiasing::NoAA) {
            framebufferBuilder.addAttachment(&frameData.framebuffer.skyboxImage.imageView);
        }
        else {
            framebufferBuilder.addAttachment(frameData.framebuffer.swapchainImageView);
        }
        framebufferBuilder.addAttachment(&frameData.framebuffer.sceneImage.imageView);
        framebufferBuilder.addAttachment(&frameData.framebuffer.glowImage.imageView);
        framebufferBuilder.addAttachment(&frameData.framebuffer.depthBuffer.imageView);
        framebufferBuilder.setWidth(static_cast<uint32_t>(viewport.extent.width));
        framebufferBuilder.setHeight(static_cast<uint32_t>(viewport.extent.height));

        VkResult result{VK_SUCCESS};
        if (!framebufferBuilder.build(frameData.framebuffer.framebuffer, &result)) {
            LUG_LOG.error("Forward::initFramebuffers: Can't create framebuffer: {}", result);
            return false;
        }
    }


    // Submit queue
    if (!_transferQueue->submit(
        imagesLayoutCmdBuffer,
        {},
        {},
        {},
        static_cast<VkFence>(fence)
    )) {
        LUG_LOG.error("Forward::initFramebuffers Can't submit work to transfer queue");
        return false;
    }

    if (!fence.wait() || !_transferQueue->waitIdle()) {
        LUG_LOG.error("Forward::initFramebuffers: Can't wait fence");
        return false;
    }

    fence.destroy();
    imagesLayoutCmdBuffer.destroy();

    return true;
}

const API::Image& Forward::getGlowOffscreenImage(uint32_t currentImageIndex) const {
    if (_framesData[currentImageIndex].framebuffer.antialiasing != Renderer::Antialiasing::NoAA) {
        return _framesData[currentImageIndex].framebuffer.sampledGlowImage.image;
    }

    return _framesData[currentImageIndex].framebuffer.glowImage.image;
}

const API::ImageView& Forward::getGlowOffscreenImageView(uint32_t currentImageIndex) const {
    if (_framesData[currentImageIndex].framebuffer.antialiasing != Renderer::Antialiasing::NoAA) {
        return _framesData[currentImageIndex].framebuffer.sampledGlowImage.imageView;
    }

    return _framesData[currentImageIndex].framebuffer.glowImage.imageView;
}

const API::Image& Forward::getSceneOffscreenImage(uint32_t currentImageIndex) const {
    if (_framesData[currentImageIndex].framebuffer.antialiasing != Renderer::Antialiasing::NoAA) {
        return _framesData[currentImageIndex].framebuffer.sampledSceneImage.image;
    }

    return _framesData[currentImageIndex].framebuffer.sceneImage.image;
}

const API::ImageView& Forward::getSceneOffscreenImageView(uint32_t currentImageIndex) const {
    if (_framesData[currentImageIndex].framebuffer.antialiasing != Renderer::Antialiasing::NoAA) {
        return _framesData[currentImageIndex].framebuffer.sampledSceneImage.imageView;
    }

    return _framesData[currentImageIndex].framebuffer.sceneImage.imageView;
}

} // Technique
} // Render
} // Vulkan
} // Graphics
} // lug
