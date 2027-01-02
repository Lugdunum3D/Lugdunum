#include <lug/Graphics/Vulkan/Render/Technique/Forward.hpp>
#include "../TemporalUpscaler.hpp"

#include <algorithm>
#include <chrono>
#include <lug/Graphics/Render/Camera/Camera.hpp>

#include <lug/Config.hpp>
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/Render/RenderScene.hpp>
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
#include <lug/Graphics/Vulkan/API/Builder/Sampler.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Semaphore.hpp>
#include <lug/Graphics/Vulkan/Render/BloomPass.hpp>
#include <lug/Graphics/Vulkan/Render/HdrPass.hpp>
#include <lug/Graphics/Vulkan/Render/Material.hpp>
#include <lug/Graphics/Vulkan/Render/Mesh.hpp>
#include <lug/Graphics/Vulkan/Render/Queue.hpp>
#include <lug/Graphics/Vulkan/Render/ShadowMapPass.hpp>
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

constexpr VkImageUsageFlags upscaleUsage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

ForwardPools::ForwardPools(Renderer& renderer) :
    cameraBuffers(renderer), bloomBuffers(renderer), shadowBuffers(renderer), materialBuffers(renderer),
    cameraSets(renderer), lightSets(renderer), materialSets(renderer), materialTextureSets(renderer), skyBoxSets(renderer) {}

Forward::Forward(Renderer& renderer, Render::View& renderView) :
    Technique(renderer, renderView), _pools(renderer.getForwardPools()) {}

Forward::~Forward() {
    destroy();
}

bool Forward::initShadowFallback(const API::CommandBuffer& commands) {
    // The descriptor must match the model shader even when no sun is active.
    const auto& device = _renderer.getDevice();
    API::Builder::Image image(device);
    image.setPreferedFormats({VK_FORMAT_D16_UNORM});
    image.setFeatureFlags(VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
    image.setExtent({1, 1, 1});
    image.setUsage(VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    API::Builder::DeviceMemory memory(device);
    memory.setMemoryFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!image.build(_shadowFallback.image) || !memory.addImage(_shadowFallback.image) || !memory.build(_fallbackMemory)) {
        return false;
    }

    API::Builder::ImageView view(device, _shadowFallback.image);
    view.setFormat(_shadowFallback.image.getFormat());
    view.setViewType(VK_IMAGE_VIEW_TYPE_2D_ARRAY);
    view.setAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT);
    API::Builder::Sampler sampler(device);
    if (_renderer.usesShadowComparison()) {
        sampler.enableComparison(VK_COMPARE_OP_LESS_OR_EQUAL);
    }
    sampler.setMinFilter(VK_FILTER_NEAREST);
    sampler.setMagFilter(VK_FILTER_NEAREST);
    sampler.setMipmapMode(VK_SAMPLER_MIPMAP_MODE_NEAREST);
    if (!view.build(_shadowFallback.imageView) || !sampler.build(_fallbackSampler)) {
        return false;
    }

    API::CommandBuffer::CmdPipelineBarrier barrier;
    barrier.imageMemoryBarriers.resize(1);
    auto& transition = barrier.imageMemoryBarriers.front();
    transition.image = &_shadowFallback.image;
    transition.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    transition.srcAccessMask = 0;
    transition.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    transition.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    commands.pipelineBarrier(barrier, 0, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);

    const VkClearDepthStencilValue lit{1.f, 0};
    const VkImageSubresourceRange range{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    vkCmdClearDepthStencilImage(static_cast<VkCommandBuffer>(commands), static_cast<VkImage>(_shadowFallback.image),
                                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &lit, 1, &range);

    transition.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    transition.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    transition.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    transition.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    commands.pipelineBarrier(barrier, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    return true;
}

bool Forward::updateShadowMap(ShadowMapConfig requested) {
    if (requested.resolution == _requestedShadowMap.resolution && requested.layerCount == _requestedShadowMap.layerCount) {
        return true;
    }

    // Only reconfiguration retires the whole set. Wait before resetting any frame fence.
    if (_shadowMapPass) {
        for (const auto& frame : _framesData) {
            if (!frame.renderFence.wait()) {
                return false;
            }
        }
        // The GUI submission can still be sampling a target after the render fence signals.
        if (!_renderer.getRenderWindow()->waitForShadowMapReads()) {
            return false;
        }
        // Retire cached descriptors before their sampled views can be destroyed and reused.
        for (auto& frame : _framesData) {
            _pools.lightSets.free(frame.lightDescriptorSet);
            frame.lightDescriptorSet = nullptr;
        }
        _shadowMapPass.reset();
    }

    // Keep rendering without shadows on failure. Retry when the setting changes.
    _requestedShadowMap = requested;
    if (requested.layerCount) {
        _shadowMapPass = ShadowMapPass::create(_renderer, requested.resolution, _framesData.size(), requested.layerCount);
    }
    return true;
}

bool Forward::render(
    const ::lug::Graphics::Render::RenderScene& scene,
    const Render::Queue& renderQueue,
    const API::Semaphore& imageReadySemaphore,
    const API::Semaphore& drawCompleteSemaphore,
    uint32_t currentImageIndex
) {
    const auto& cascades = _renderView.getShadowCascades();
    const auto layerCount = cascades.layout.count;
    if (!updateShadowMap({layerCount ? cascades.layers.front().mapResolution : 0u, layerCount})) {
        return false;
    }

    FrameData& frameData = _framesData[currentImageIndex];
    auto& stats = _renderer.getCurrentFrameStats();

    if (!frameData.transferFence.wait() || !frameData.renderFence.wait() || !_hdrPass->waitForOutput(currentImageIndex)) {
        return false;
    }
    _gpuProfiler.collect(currentImageIndex, stats.gpu);
    const bool motion = _renderer.hasMotionVectors();
    if (motion) {
        auto camera = _renderView.getCamera();
        if (!(stats.frameTimeMs > 0.f)) _motion.reset();
        _motion.begin(stats.frameNumber, camera->getHandle().value, _renderView.getHistoryRevision(),
                      camera->getProjectionMatrix() * camera->getViewMatrix(), scene);
        if (_renderer.hasTemporalJitter()) {
            _jitter.advance(_motion.valid(), _resolution.renderExtent.width, _resolution.displayArea.extent.width);
        }
    }

    // Allocate the blur chain only on first use. Keep it when toggling back
    // to the scene so in-flight frames can finish without a device stall.
    const bool bloom = _renderer.isBloomEnabled();
    if (bloom && !_bloomPass) {
        auto pass = std::make_unique<BloomPass>(_renderer, *_renderer.getRenderWindow(), *this);
        if (!pass->init() || !pass->onSwapchainRecreated(true)) return false;
        _bloomPass = std::move(pass);
    }

    const auto& viewport = _renderView.getViewport();
    const auto extent = _resolution.renderExtent;
    // Preserve fractional native viewports (e.g. half an odd-sized window).
    // Forward+ and rasterization must use the same pixel coordinates.
    const float width = _resolution.isScaled() ? static_cast<float>(extent.width) : viewport.extent.width;
    const float height = _resolution.isScaled() ? static_cast<float>(extent.height) : viewport.extent.height;

    const auto& lights = renderQueue.getLights();
    const auto start = std::chrono::steady_clock::now();
    if (_renderView.isForwardPlusEnabled() && _renderView.isFrustumCullingEnabled() && lights.size() > 32) {
        auto camera = _renderView.getCamera();
        _lightGrid.build(lights, camera->getViewMatrix(), camera->getProjectionMatrix(),
                         camera->getZNear(), camera->getZFar(), width, height);
    } else {
        _lightGrid.header = {};
    }
    // Highly overlapping lights leave the shader paying for both paths.
    // Use the uniform list when the tile test discards less than one eighth.
    const auto& grid = _lightGrid.header;
    if (!grid.words || 8u * _lightGrid.coveredTiles > 7u * lights.size() * grid.columns * grid.rows) {
        _lightGrid.header = {};
        _lightGrid.masks.clear();
    }

    // Reuse only this view's retired slot. Publish a replacement after mapping
    // succeeds, releasing the cached set while its old buffer is still alive.
    const auto maskWords = _lightGrid.masks.size();
    if (!frameData.lights || !frameData.lights->fits(lights.size(), maskWords)) {
        auto replacement = BufferPool::LightBuffer::create(_renderer, lights.size(), maskWords, frameData.lights.get());
        if (!replacement) {
            LUG_LOG.error("Forward::render: Can't allocate storage for {} lights", lights.size());
            return false;
        }
        _pools.lightSets.free(frameData.lightDescriptorSet);
        frameData.lightDescriptorSet = nullptr;
        frameData.lights = std::move(replacement);
    }
    frameData.lights->write(lights, _lightGrid);
    stats.forwardPlusViews += maskWords != 0;
    stats.lightGridMs += std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();

    if (!frameData.transferCmdBuffer.reset() || !frameData.transferCmdBuffer.begin()) {
        return false;
    }

    // Get the new (or old) bloom buffer
    {
        const BufferPool::SubBuffer* bloomBuffer = _pools.bloomBuffers.allocate(frameData.transferCmdBuffer, _renderer.getBlurThreshold(), _renderer.isBloomDirty());

        if (!bloomBuffer) {
            LUG_LOG.error("Forward::render: Can't allocate bloom buffer");
            return false;
        }

        _pools.bloomBuffers.free(frameData.bloomBuffer);
        frameData.bloomBuffer = bloomBuffer;
    }

    // Get the new (or old) camera buffer
    {
        // The GPU shifts only raster positions. Culling, light tiles and shadows keep the original projection.
        const Math::Vec4f jitter{2.f * _jitter.x / width, 2.f * _jitter.y / height,
                                 _upscaler ? _renderer.getInfo().temporalMipBias : 0.f, 0.f};
        const auto* cameraBuffer = _pools.cameraBuffers.allocate(frameData.transferCmdBuffer, *_renderView.getCamera(), jitter);

        if (!cameraBuffer) {
            LUG_LOG.error("Forward::render: Can't allocate camera buffer");
            return false;
        }

        _pools.cameraBuffers.free(frameData.cameraBuffer);
        frameData.cameraBuffer = cameraBuffer;
    }

    if (!frameData.renderCmdBuffer.reset() || !frameData.renderCmdBuffer.begin()) {
        return false;
    }

    const bool resolve = frameData.framebuffer.antialiasing != Renderer::Antialiasing::NoAA;
    _gpuProfiler.begin(frameData.renderCmdBuffer, currentImageIndex, {_shadowMapPass != nullptr, resolve, bloom, _upscaler != nullptr});
    using ShadowFilter = ::lug::Graphics::Render::ShadowFilter;
    const auto* shadowLight = scene.getShadowLight();
    const auto filter = _renderer.usesShadowComparison() && shadowLight ? shadowLight->shadows.filter : ShadowFilter::Hard;
    if (_shadowMapPass) {
        uint32_t drawCalls = 0;
        if (!_shadowMapPass->record(frameData.renderCmdBuffer, currentImageIndex, scene, cascades,
                                    drawCalls, &stats.shadowMaps)) {
            return false;
        }
        stats.shadowLayers += layerCount;
        stats.shadowDrawCalls += drawCalls;
        _renderer.getRenderWindow()->publishShadowMap(_renderView, _shadowMapPass->getRawDepth(currentImageIndex));
    }

    VkDescriptorImageInfo sampledDepth{};
    if (_shadowMapPass) {
        sampledDepth = _shadowMapPass->getLightingDepth(currentImageIndex, filter != ShadowFilter::Hard);
    } else {
        if (!static_cast<VkSampler>(_fallbackSampler) && !initShadowFallback(frameData.renderCmdBuffer)) {
            LUG_LOG.error("Forward::render: Can't create neutral shadow texture");
            return false;
        }
        sampledDepth = {static_cast<VkSampler>(_fallbackSampler), static_cast<VkImageView>(_shadowFallback.imageView),
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    }

    auto basePipelineId = Pipeline::getModelBaseId();

    // Rebuild the base pipeline id using the antialiasing (to make it compatible)
    {
        auto extraPart = basePipelineId.getModelExtraPart();
        extraPart.antialiasing = static_cast<uint32_t>(frameData.framebuffer.antialiasing);
        extraPart.motionVectors = motion;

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

        // Geometry, light tiles and resolves use view-local pixels. Only HDR places the result.
        beginRenderPass.renderArea = {{0, 0}, extent};

        const auto& clearColor = _renderView.getClearColor();
        beginRenderPass.clearValues.resize(4);
        // Attachment 0 remains available to WithBackground captures. Only attachment 1 feeds tone mapping.
        beginRenderPass.clearValues[0].color = {{clearColor.r(), clearColor.g(), clearColor.b(), 1.0f}};
        beginRenderPass.clearValues[1].color = {{clearColor.r(), clearColor.g(), clearColor.b(), 1.0f}};
        beginRenderPass.clearValues[2].color = {{0.0f, 0.0f, 0.0f, 0.0f}};
        beginRenderPass.clearValues[3].depthStencil = {1.0f, 0};

        _gpuProfiler.beginScene(frameData.renderCmdBuffer, currentImageIndex);
        frameData.renderCmdBuffer.beginRenderPass(*renderPass, beginRenderPass);

        const VkViewport vkViewport{
            /* vkViewport.x         */ static_cast<float>(beginRenderPass.renderArea.offset.x),
            /* vkViewport.y         */ static_cast<float>(beginRenderPass.renderArea.offset.y),
            /* vkViewport.width     */ width,
            /* vkViewport.height    */ height,
            /* vkViewport.minDepth  */ viewport.minDepth,
            /* vkViewport.maxDepth  */ viewport.maxDepth,
        };

        frameData.renderCmdBuffer.setViewport({vkViewport});
        frameData.renderCmdBuffer.setScissor({_resolution.localScissor(getDisplayScissor())});
    }

    // Get the new (or old) camera descriptor set
    {
        const DescriptorSetCache::DescriptorSet* cameraDescriptorSet = _pools.cameraSets.allocate(*frameData.cameraBuffer, *frameData.bloomBuffer);

        if (!cameraDescriptorSet) {
            LUG_LOG.error("Forward::render: Can't allocate camera descriptor set");
            return false;
        }

        _pools.cameraSets.free(frameData.cameraDescriptorSet);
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

    // Hold on to the old material references until their replacements are acquired.
    std::vector<const BufferPool::SubBuffer*> materialBuffers;
    std::vector<const DescriptorSetCache::DescriptorSet*> materialDescriptorSets;
    std::vector<const DescriptorSetCache::DescriptorSet*> materialTexturesDescriptorSets;

    // Bind a default pipeline for the rendering
    frameData.renderCmdBuffer.bindPipeline(_renderer.getPipeline(basePipelineId)->getPipelineAPI());

    // Render objects
    {
        const auto sun = _shadowMapPass ? renderQueue.getShadowLightIndex() : -1;
        const auto shadowData = BufferPool::makeShadowData(
            cascades, sun, lights.size(), filter, _renderView.getShadowDebugMode(), shadowLight && shadowLight->shadows.blendEnabled);
        _pools.shadowBuffers.free(frameData.shadowBuffer);
        frameData.shadowBuffer = _pools.shadowBuffers.allocate(frameData.transferCmdBuffer, shadowData);
        if (!frameData.shadowBuffer) {
            LUG_LOG.error("Forward::render: Can't allocate shadow buffer");
            return false;
        }
        if (shadowData.lightIndex >= 0) {
            stats.shadowFilterMask |= 1u << shadowData.filterMode;
            for (uint32_t layer = 0; layer + 1 < shadowData.cascadeCount; ++layer) {
                stats.shadowMaps.blendBands += shadowData.blendStart[layer] < shadowData.splitFar[layer];
            }
        }

        const auto* set = _pools.lightSets.allocate(frameData.lights->descriptor(), *frameData.shadowBuffer,
                                                    frameData.lights->gridDescriptor(), sampledDepth);
        if (!set) {
            LUG_LOG.error("Forward::render: Can't allocate light descriptor set");
            return false;
        }
        _pools.lightSets.free(frameData.lightDescriptorSet);
        frameData.lightDescriptorSet = set;
        const API::CommandBuffer::CmdBindDescriptors lightBind{
            /* pipelineLayout */ *_renderer.getPipeline(basePipelineId)->getPipelineAPI().getLayout(),
            /* pipelineBindPoint */ VK_PIPELINE_BIND_POINT_GRAPHICS,
            /* firstSet */ 1,
            /* descriptorSets */ {&set->getDescriptorSet()},
            /* dynamicOffsets */ {frameData.shadowBuffer->getOffset()},
        };
        frameData.renderCmdBuffer.bindDescriptorSets(lightBind);

        for (const auto& it : renderQueue.getPrimitiveSets()) {
            // Bind pipeline
            // Keep the original uniform loop on the fast path. The two
            // pipelines share descriptor layouts and compile on first use.
            auto pipeline = _renderer.getPipeline(maskWords ? it.first.withForwardPlus() : it.first);
            if (!pipeline) {
                LUG_LOG.error("Forward::render: Can't create model pipeline");
                return false;
            }
            frameData.renderCmdBuffer.bindPipeline(pipeline->getPipelineAPI());

            // Display primitive set by primitive set
            for (const auto& instance : it.second) {
                const auto& primitive = *instance.primitive;
                const auto& primitiveSet = *primitive.primitiveSet;
                auto& material = *instance.material;

                const auto layout = static_cast<VkPipelineLayout>(*pipeline->getPipelineAPI().getLayout());
                if (motion) {
                    const Math::Mat4x4f transforms[]{primitive.worldTransform, _motion.previousMVP(primitive)};
                    static_assert(sizeof(transforms) == 128, "Two matrices must fit in 128 bytes");
                    frameData.renderCmdBuffer.pushConstants({layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(transforms), transforms});
                } else {
                    frameData.renderCmdBuffer.pushConstants({layout, VK_SHADER_STAGE_VERTEX_BIT, 0,
                                                            sizeof(primitive.worldTransform), &primitive.worldTransform});
                }

                // Get the new (or old) material buffer
                const BufferPool::SubBuffer* materialBuffer = _pools.materialBuffers.allocate(frameData.transferCmdBuffer, material);
                materialBuffers.push_back(materialBuffer);

                if (!materialBuffer) {
                    LUG_LOG.error("Forward::render: Can't allocate material buffer");
                    return false;
                }

                // Get the new (or old) material descriptor set
                const DescriptorSetCache::DescriptorSet* materialDescriptorSet = _pools.materialSets.allocate(*materialBuffer);
                materialDescriptorSets.push_back(materialDescriptorSet);

                if (!materialDescriptorSet) {
                    LUG_LOG.error("Forward::render: Can't allocate material descriptor set");
                    return false;
                }

                std::vector<const API::DescriptorSet*> materialDescriptorSetsBind{&materialDescriptorSet->getDescriptorSet()};

                if (pipeline->getPipelineAPI().getLayout()->getDescriptorSetLayouts().size() > 3) {
                    // Get the new (or old) material descriptor set
                    const DescriptorSetCache::DescriptorSet* materialTexturesDescriptorSet = _pools.materialTextureSets.allocate(
                        pipeline->getPipelineAPI(),
                        [this, &material]() {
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
                                textures.push_back(_renderer.getBrdfLut());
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
                    stats.triangles += uint64_t(primitive.triangleCount) * cmdDrawIndexed.instanceCount;
                } else {
                    const API::CommandBuffer::CmdDraw cmdDraw {
                        /* cmdDrawIndexed.vertexCount   */ primitiveSet.position->buffer.elementsCount,
                        /* cmdDrawIndexed.instanceCount */ 1,
                    };

                    frameData.renderCmdBuffer.draw(cmdDraw);
                    stats.triangles += uint64_t(primitive.triangleCount) * cmdDraw.instanceCount;
                }
                ++stats.sceneDrawCalls;
            }
        }
    }

    // Render skybox
    {
        const auto& skyBox = renderQueue.getSkyBox();

        if (skyBox && skyBox->getBackgroundTexture()) {
            Pipeline::Id pipelineId = Pipeline::getSkyboxBaseId();

            {
                Pipeline::Id::Skybox::ExtraPart extraPart;
                extraPart.antialiasing = static_cast<uint32_t>(frameData.framebuffer.antialiasing);
                extraPart.motionVectors = motion;

                pipelineId = Pipeline::Id::createSkybox(extraPart);
            }

            const auto& pipeline = _renderer.getPipeline(pipelineId);

            Resource::SharedPtr<Render::Texture> skyBoxTexture =  Resource::SharedPtr<Render::Texture>::cast(skyBox->getBackgroundTexture());
            // Get the new (or old) skyBox descriptor set
            {
                const DescriptorSetCache::DescriptorSet* skyBoxDescriptorSet = _pools.skyBoxSets.allocate(skyBoxTexture.get());

                if (!skyBoxDescriptorSet) {
                    LUG_LOG.error("Forward::render: Can't allocate skyBox descriptor set");
                    return false;
                }

                _pools.skyBoxSets.free(frameData.skyBoxDescriptorSet);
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

            const auto& previous = _motion.previousVP();
            frameData.renderCmdBuffer.pushConstants({static_cast<VkPipelineLayout>(*pipeline->getPipelineAPI().getLayout()),
                                                    VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(previous), &previous});
            auto& primitiveSet = _renderer.getSkyBoxMesh()->getPrimitiveSets()[0];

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
            ++stats.skyBoxDrawCalls;
        }
    }

    // Free and replace previous materialBuffers
    {
        for (const auto& subBuffer : frameData.materialBuffers) {
            _pools.materialBuffers.free(subBuffer);
        }

        frameData.materialBuffers = materialBuffers;
    }

    // Free and replace previous materialDescriptorSets
    {
        for (const auto& descriptorSet : frameData.materialDescriptorSets) {
            _pools.materialSets.free(descriptorSet);
        }

        frameData.materialDescriptorSets = materialDescriptorSets;
    }

    // Free and replace previous materialTexturesDescriptorSets
    {
        for (const auto& descriptorSet : frameData.materialTexturesDescriptorSets) {
            _pools.materialTextureSets.free(descriptorSet);
        }

        frameData.materialTexturesDescriptorSets = materialTexturesDescriptorSets;
    }

    // End of the render pass
    frameData.renderCmdBuffer.endRenderPass();
    _gpuProfiler.endGeometry(frameData.renderCmdBuffer, currentImageIndex);

    // Resolve the image if antialiasing is enabled
    if (resolve) {
        const auto& fb = frameData.framebuffer;
        struct ResolvePair {
            const API::Image* src;
            const API::Image* dst;
        };
        const ResolvePair resolves[] = {
            {&fb.skyboxImage.image, &getBackgroundImage(currentImageIndex)},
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

        constexpr VkImageSubresourceLayers color{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        const VkImageResolve imageResolve{color, {}, color, {}, {extent.width, extent.height, 1}};
        for (const auto& pair : resolves) {
            vkCmdResolveImage(
                static_cast<VkCommandBuffer>(frameData.renderCmdBuffer),
                static_cast<VkImage>(*pair.src), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                static_cast<VkImage>(*pair.dst), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                1, &imageResolve
            );
        }

        frameData.renderCmdBuffer.pipelineBarrier(afterResolve, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
        _gpuProfiler.endResolve(frameData.renderCmdBuffer, currentImageIndex);
    }

    if (_upscaler) {
        const auto& images = frameData.framebuffer;
        if (!_upscaler->dispatch(frameData.renderCmdBuffer, frameData.renderFence, images.sceneImage.image,
                                images.depthBuffer.image, images.glowImage.image, images.sampledSceneImage.image,
                                *_renderView.getCamera(), _jitter, stats.frameTimeMs, !_motion.valid())) {
            return false;
        }
        _gpuProfiler.endResolve(frameData.renderCmdBuffer, currentImageIndex);
    }

    if (!frameData.renderCmdBuffer.end() || !frameData.transferCmdBuffer.end()) {
        return false;
    }

    // Leave the slot reusable on any earlier preparation or recording failure.
    if (!frameData.transferFence.reset() || !_transferQueue->submit(
        frameData.transferCmdBuffer,
        {static_cast<VkSemaphore>(frameData.transferSemaphore)},
        {static_cast<VkSemaphore>(imageReadySemaphore)},
        {VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT},
        static_cast<VkFence>(frameData.transferFence)
    ) || !frameData.renderFence.reset() || !_graphicsQueue->submit(
        frameData.renderCmdBuffer,
        {static_cast<VkSemaphore>(frameData.drawPassCompleteSemaphore)},
        {static_cast<VkSemaphore>(frameData.transferSemaphore)},
        {VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT},
        static_cast<VkFence>(frameData.renderFence)
    )) {
        LUG_LOG.error("Forward::render: Failed draw pass");
        return false;
    }

    std::vector<VkSemaphore> waitSemaphores {static_cast<VkSemaphore>(frameData.drawPassCompleteSemaphore)};
    std::vector<VkSemaphore> signalSemaphores {static_cast<VkSemaphore>(drawCompleteSemaphore)};
    if (bloom) {
        return _bloomPass->render(waitSemaphores, currentImageIndex) &&
            _hdrPass->render(_bloomPass->output(currentImageIndex), HdrPass::Input::Bloom,
                {static_cast<VkSemaphore>(_bloomPass->sampled(currentImageIndex))},
                {static_cast<VkSemaphore>(_bloomPass->ready(currentImageIndex))}, currentImageIndex) &&
            _bloomPass->restore(signalSemaphores, currentImageIndex);
    }
    const auto input = _upscaler ? HdrPass::Input::Upscaled : HdrPass::Input::Scene;
    return _hdrPass->render(getSceneOffscreenImageView(currentImageIndex), input,
                            signalSemaphores, waitSemaphores, currentImageIndex);
}

bool Forward::init(const std::vector<API::ImageView>& imageViews) {
    if (imageViews.empty()) {
        return false;
    }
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

    _hdrPass = std::make_unique<HdrPass>(_renderer, *_renderer.getRenderWindow(), *this, _gpuProfiler);
    const double scale = _renderer.usesTemporalUpscaling() ? 2.0 / 3.0 : _renderer.getInfo().renderScale;
    return _hdrPass->init() && configureResolution(imageViews, scale);
}

bool Forward::initFrameData(size_t count) {
    API::Builder::Fence fenceBuilder(_renderer.getDevice());
    fenceBuilder.setFlags(VK_FENCE_CREATE_SIGNALED_BIT);

    API::Builder::CommandBuffer graphicsCommandBufferBuilder(_renderer.getDevice(), _graphicsCommandPool);
    graphicsCommandBufferBuilder.setLevel(VK_COMMAND_BUFFER_LEVEL_PRIMARY);

    API::Builder::CommandBuffer transferCommandBufferBuilder(_renderer.getDevice(), _transferCommandPool);
    transferCommandBufferBuilder.setLevel(VK_COMMAND_BUFFER_LEVEL_PRIMARY);

    API::Builder::Semaphore semaphoreBuilder(_renderer.getDevice());

    // Image views point into their own frame. Never relocate live FrameData elements.
    std::vector<FrameData> next(count);
    VkResult result{VK_SUCCESS};
    for (auto& frame : next) {
        if (!fenceBuilder.build(frame.renderFence, &result) ||
            !fenceBuilder.build(frame.transferFence, &result) ||
            !semaphoreBuilder.build(frame.transferSemaphore, &result) ||
            !semaphoreBuilder.build(frame.drawPassCompleteSemaphore, &result)) {
            LUG_LOG.error("Forward::initFrameData: Can't create synchronization objects: {}", result);
            return false;
        }
        if (!graphicsCommandBufferBuilder.build(frame.renderCmdBuffer, &result) ||
            !transferCommandBufferBuilder.build(frame.transferCmdBuffer, &result)) {
            LUG_LOG.error("Forward::initFrameData: Can't create command buffers: {}", result);
            return false;
        }
    }

    // Retire the old attachments before allocating any of the new images.
    destroyFrameData();
    _framesData.swap(next);

    // The window has retired ImGui reads and destroyFrameData returned all
    // lighting descriptors. No old depth view is referenced at this point.
    if (_shadowMapPass) {
        if (!_shadowMapPass->rebuildFrameResources(_renderer, count)) {
            // Same neutral fallback as updateShadowMap. Do not retry every frame.
            _shadowMapPass.reset();
        }
    } else {
        // A smaller swapchain can make a previously failed allocation feasible.
        _requestedShadowMap = {};
    }
    return true;
}

void Forward::destroy() {
    if (_graphicsQueue) {
        _graphicsQueue->waitIdle();
        _graphicsQueue = nullptr;
    }
    if (_transferQueue) {
        _transferQueue->waitIdle();
        _transferQueue = nullptr;
    }

    _hdrPass.reset();
    _upscaler.reset();
    _bloomPass.reset();
    destroyFrameData();
    _gpuProfiler.destroy();
    _shadowMapPass.reset();
    _requestedShadowMap = {};
    _fallbackSampler.destroy();
    _shadowFallback.imageView.destroy();
    _shadowFallback.image.destroy();
    _fallbackMemory.destroy();
    _graphicsCommandPool.destroy();
    _transferCommandPool.destroy();
}

void Forward::destroyFrameData() {
    // Return borrowed references to the renderer before releasing their targets.
    for (const auto& frame : _framesData) {
        _pools.cameraSets.free(frame.cameraDescriptorSet);
        _pools.skyBoxSets.free(frame.skyBoxDescriptorSet);
        _pools.lightSets.free(frame.lightDescriptorSet);
        for (auto* set : frame.materialDescriptorSets) {
            _pools.materialSets.free(set);
        }
        for (auto* set : frame.materialTexturesDescriptorSets) {
            _pools.materialTextureSets.free(set);
        }

        _pools.bloomBuffers.free(frame.bloomBuffer);
        _pools.cameraBuffers.free(frame.cameraBuffer);
        _pools.shadowBuffers.free(frame.shadowBuffer);
        for (auto* buffer : frame.materialBuffers) {
            _pools.materialBuffers.free(buffer);
        }
    }

    // FrameData owns the framebuffers, attachments and command buffers.
    _framesData.clear();
}

bool Forward::onSwapchainRecreated(const std::vector<API::ImageView>& imageViews) {
    return !_framesData.empty() && configureResolution(imageViews, _resolution.scale);
}

bool Forward::releasePostProcess(bool rebuildOffscreen) {
    return _hdrPass->releaseSwapchainResources(rebuildOffscreen) &&
        (!_bloomPass || _bloomPass->releaseSwapchainResources(rebuildOffscreen));
}

bool Forward::rebuildPostProcess(bool rebuildOffscreen) {
    return _hdrPass->onSwapchainRecreated(_graphicsCommandPool) &&
        (!_bloomPass || _bloomPass->onSwapchainRecreated(rebuildOffscreen));
}

bool Forward::configureResolution(const std::vector<API::ImageView>& imageViews, double scale) {
    const auto& viewport = _renderView.getViewport();
    if (imageViews.empty()) {
        return false;
    }
    const auto& target = imageViews.front().getImage()->getExtent();
    // Bound the floating-point view coordinates before conversion to Vulkan pixels.
    if (!(viewport.extent.width > 0.f && viewport.extent.width <= target.width &&
          viewport.extent.height > 0.f && viewport.extent.height <= target.height &&
          viewport.offset.x >= 0.f && viewport.offset.x < target.width &&
          viewport.offset.y >= 0.f && viewport.offset.y < target.height)) {
        return false;
    }
    const auto next = RenderResolution::fromDisplay(
        {static_cast<uint32_t>(viewport.extent.width), static_cast<uint32_t>(viewport.extent.height)}, scale,
        {static_cast<int32_t>(viewport.offset.x), static_cast<int32_t>(viewport.offset.y)});
    if (!next.fits({target.width, target.height})) {
        LUG_LOG.error("Forward: display area outside the presentation image");
        return false;
    }
    const auto& targets = _renderer.getRenderWindow()->getForwardTargets();
    const auto samples = ForwardTargets::sampleCount(_renderer.getAntialiasing());
    if (_renderer.hasMotionVectors() && !targets.supportsVelocity(next.renderExtent)) {
        LUG_LOG.error("Forward: unsupported RG16F velocity attachment");
        return false;
    }
    if (!targets.supports(next.renderExtent, samples, next.isScaled())) {
        LUG_LOG.error("Forward: unsupported {}x{} at {}x MSAA (sampled depth: {})",
                      next.renderExtent.width, next.renderExtent.height, static_cast<uint32_t>(samples), next.isScaled());
        return false;
    }

    // The display can change by a pixel while the rounded internal size stays the same.
    const bool temporal = _renderer.usesTemporalUpscaling();
    if (temporal) {
        // The provider allocates half-resolution intermediates, rounding down.
        if (next.renderExtent.width < 2 || next.renderExtent.height < 2 ||
            !next.isScaled() || targets.depth != VK_FORMAT_D32_SFLOAT) {
            LUG_LOG.error("Temporal Quality requires sampled D32 depth and a reduced input of at least 2x2");
            return false;
        }
        VkImageFormatProperties output{};
        if (vkGetPhysicalDeviceImageFormatProperties(_renderer.getPhysicalDeviceInfo()->handle, targets.scene,
                VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, upscaleUsage, 0, &output) != VK_SUCCESS ||
            next.displayArea.extent.width > output.maxExtent.width || next.displayArea.extent.height > output.maxExtent.height ||
            !(output.sampleCounts & VK_SAMPLE_COUNT_1_BIT)) {
            LUG_LOG.error("Temporal Quality: unsupported display-sized HDR storage image");
            return false;
        }
    }
    const bool rebuildOffscreen = imageViews.size() != _framesData.size() ||
        (temporal && (_resolution.displayArea.extent.width != next.displayArea.extent.width ||
                      _resolution.displayArea.extent.height != next.displayArea.extent.height)) ||
        !static_cast<VkImage>(_framesData.front().framebuffer.depthBuffer.image) ||
        _framesData.front().framebuffer.antialiasing != _renderer.getAntialiasing() ||
        _resolution.renderExtent.width != next.renderExtent.width ||
        _resolution.renderExtent.height != next.renderExtent.height || _resolution.isScaled() != next.isScaled();

    if (!_framesData.empty() && !releasePostProcess(rebuildOffscreen)) {
        return false;
    }
    _motion.reset();
    _resolution = next;
    _upscaler.reset();
    if (temporal) {
        auto upscaler = std::make_unique<TemporalUpscaler>();
        if (!upscaler->init(_renderer, next)) {
            _resolution.renderExtent = {};
            return false;
        }
        _upscaler = std::move(upscaler);
    }
    if (!rebuildFrameResources(imageViews, rebuildOffscreen) ||
        !rebuildPostProcess(rebuildOffscreen)) {
        // A valid first slot doesn't imply all remaining attachments survived.
        // Force a complete rebuild on retry while retaining the requested scale.
        _resolution.renderExtent = {};
        return false;
    }
    return true;
}

// The GPU must be idle and dependent passes must have released their image bindings.
bool Forward::rebuildFrameResources(const std::vector<API::ImageView>& imageViews, bool rebuildOffscreen) {
    if (imageViews.empty()) {
        return false;
    }
    if (imageViews.size() != _framesData.size()) {
        if (!initFrameData(imageViews.size())) {
            return false;
        }
        // Initial setup and count changes both retire the old command buffers
        // before replacing their timestamp storage. Bloom keeps the same profiler.
        if (_renderer.getInfo().gpuProfiling) {
            _gpuProfiler.init(_renderer.getDevice(), _graphicsQueue->getQueueFamily()->getIdx(),
                              static_cast<uint32_t>(imageViews.size()));
        }
        rebuildOffscreen = true;
    } else {
        // Indices now refer to new images, even when the pool still fits.
        _gpuProfiler.discardPendingSamples();
    }
    for (size_t i = 0; i < imageViews.size(); ++i) {
        auto& frame = _framesData[i];
        if (static_cast<VkFramebuffer>(frame.framebuffer.framebuffer) && !frame.renderCmdBuffer.reset()) {
            return false;
        }
        frame.framebuffer.swapchainImageView = &imageViews[i];
        if (rebuildOffscreen && !initAttachments(frame)) {
            return false;
        }
        // A VkFramebuffer captures attachment handles at creation, even at the same resolution.
        if (!buildFramebuffer(frame)) {
            return false;
        }
    }

    return true;
}

bool Forward::initAttachments(FrameData& frameData) {
    const auto& targets = _renderer.getRenderWindow()->getForwardTargets();
    const VkExtent3D extent{_resolution.renderExtent.width, _resolution.renderExtent.height, 1};
    const auto aa = _renderer.getAntialiasing();
    const auto samples = ForwardTargets::sampleCount(aa);

    auto& fb = frameData.framebuffer;
    fb.framebuffer.destroy();
    for (auto* attachment : {&fb.depthBuffer, &fb.skyboxImage, &fb.sceneImage, &fb.glowImage,
                             &fb.sampledSkyboxImage, &fb.sampledSceneImage, &fb.sampledGlowImage}) {
        attachment->imageView.destroy();
        attachment->image.destroy();
    }
    fb.memory.destroy();
    fb.antialiasing = aa;

    // Build images
    {
        API::Builder::DeviceMemory deviceMemoryBuilder(_renderer.getDevice());
        deviceMemoryBuilder.setMemoryFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

        // Create render image
        {
            API::Builder::Image imageBuilder(_renderer.getDevice());

            imageBuilder.setUsage(ForwardTargets::colorUsage);
            imageBuilder.setFeatureFlags(VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT);
            imageBuilder.setExtent(extent);

            VkResult result{VK_SUCCESS};
            const auto buildColor = [&](API::Image& image, VkFormat format) {
                imageBuilder.setPreferedFormats({format});
                return imageBuilder.build(image, &result);
            };

            imageBuilder.setSampleCount(samples);
            if (!buildColor(fb.skyboxImage.image, targets.presentation) ||
                !buildColor(fb.sceneImage.image, targets.scene) ||
                !buildColor(fb.glowImage.image, _renderer.hasMotionVectors() ? ForwardTargets::velocity : targets.bloom)) {
                LUG_LOG.error("Forward::initAttachments: Can't create render image: {}", result);
                return false;
            }

            imageBuilder.setSampleCount(VK_SAMPLE_COUNT_1_BIT);
            if (!buildColor(fb.sampledSkyboxImage.image, targets.presentation) ||
                !buildColor(fb.sampledGlowImage.image, targets.bloom)) {
                LUG_LOG.error("Forward::initAttachments: Can't create sampled image: {}", result);
                return false;
            }
            if (_upscaler) {
                // MSAA is disabled. Reuse the resolve slot for the display-sized HDR output.
                const auto display = _resolution.displayArea.extent;
                imageBuilder.setExtent({display.width, display.height, 1});
                imageBuilder.setUsage(upscaleUsage);
                imageBuilder.setFeatureFlags(VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
            }
            if (!buildColor(fb.sampledSceneImage.image, targets.scene)) {
                LUG_LOG.error("Forward: cannot allocate the reconstructed scene ({})", result);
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

            imageBuilder.setUsage(_resolution.isScaled() ? ForwardTargets::sampledDepthUsage : ForwardTargets::depthUsage);
            imageBuilder.setPreferedFormats({targets.depth});
            imageBuilder.setFeatureFlags(VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                         (_resolution.isScaled() ? VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT : 0u));
            imageBuilder.setSampleCount(samples);
            imageBuilder.setExtent(extent);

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
        pipelineBarrier.imageMemoryBarriers[0].image = &fb.sampledSkyboxImage.image;
        imagesLayoutCmdBuffer.pipelineBarrier(pipelineBarrier, VK_DEPENDENCY_BY_REGION_BIT);

        // Scene image
        if (!_upscaler) {
            pipelineBarrier.imageMemoryBarriers[0].image = &fb.sampledSceneImage.image;
            imagesLayoutCmdBuffer.pipelineBarrier(pipelineBarrier, VK_DEPENDENCY_BY_REGION_BIT);
        }

        // Glow image
        pipelineBarrier.imageMemoryBarriers[0].image = &fb.sampledGlowImage.image;
        imagesLayoutCmdBuffer.pipelineBarrier(pipelineBarrier, VK_DEPENDENCY_BY_REGION_BIT);

        if (!imagesLayoutCmdBuffer.end()) {
            LUG_LOG.error("Forward::init: Can't end the images layout command buffer");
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

VkRect2D Forward::getDisplayScissor() const {
    const auto& rect = _renderView.getScissor();
    if (!(rect.extent.width > 0 && rect.extent.height > 0)) return {};
    return _resolution.displayScissor({
        {static_cast<int32_t>(rect.offset.x), static_cast<int32_t>(rect.offset.y)},
        {static_cast<uint32_t>(rect.extent.width), static_cast<uint32_t>(rect.extent.height)}
    });
}

bool Forward::usesSwapchainBackground(const FrameData& frame) const {
    // A partial view must not discard other views when its geometry pass clears attachment 0.
    const auto& target = frame.framebuffer.swapchainImageView->getImage()->getExtent();
    const auto clip = getDisplayScissor();
    return _resolution.renderExtent.width == target.width && _resolution.renderExtent.height == target.height &&
           clip.extent.width == target.width && clip.extent.height == target.height;
}

const API::ImageView* Forward::backgroundView(const FrameData& frame) const {
    const auto& fb = frame.framebuffer;
    return !usesSwapchainBackground(frame) || fb.antialiasing != Renderer::Antialiasing::NoAA
        ? &fb.skyboxImage.imageView : fb.swapchainImageView;
}

bool Forward::buildFramebuffer(FrameData& frameData) {
    auto baseId = Pipeline::getModelBaseId();
    auto extra = baseId.getModelExtraPart();
    const auto& fb = frameData.framebuffer;
    extra.antialiasing = static_cast<uint32_t>(fb.antialiasing);
    extra.motionVectors = _renderer.hasMotionVectors();
    const auto& pipeline = _renderer.getPipeline(Pipeline::Id::createModel(
        baseId.getModelPrimitivePart(), baseId.getModelMaterialPart(), extra));
    if (!pipeline) {
        return false;
    }

    API::Builder::Framebuffer builder(_renderer.getDevice());
    builder.setRenderPass(pipeline->getPipelineAPI().getRenderPass());
    builder.addAttachment(backgroundView(frameData));
    builder.addAttachment(&fb.sceneImage.imageView);
    builder.addAttachment(&fb.glowImage.imageView);
    builder.addAttachment(&fb.depthBuffer.imageView);
    builder.setWidth(fb.depthBuffer.image.getExtent().width);
    builder.setHeight(fb.depthBuffer.image.getExtent().height);

    VkResult result{VK_SUCCESS};
    if (!builder.build(frameData.framebuffer.framebuffer, &result)) {
        LUG_LOG.error("Forward::buildFramebuffer: Can't create framebuffer: {}", result);
        return false;
    }
    return true;
}

ToneMappingCapture* Forward::getToneMappingCapture() {
    return _hdrPass ? &_hdrPass->getToneMappingCapture() : nullptr;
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

const API::Image& Forward::getBackgroundImage(uint32_t currentImageIndex) const {
    const auto& frame = _framesData[currentImageIndex];
    const auto& fb = frame.framebuffer;
    if (usesSwapchainBackground(frame)) {
        return *fb.swapchainImageView->getImage();
    }
    return fb.antialiasing == Renderer::Antialiasing::NoAA ? fb.skyboxImage.image : fb.sampledSkyboxImage.image;
}

const API::Image& Forward::getSceneOffscreenImage(uint32_t currentImageIndex) const {
    if (_upscaler || _framesData[currentImageIndex].framebuffer.antialiasing != Renderer::Antialiasing::NoAA) {
        return _framesData[currentImageIndex].framebuffer.sampledSceneImage.image;
    }

    return _framesData[currentImageIndex].framebuffer.sceneImage.image;
}

const API::ImageView& Forward::getSceneOffscreenImageView(uint32_t currentImageIndex) const {
    if (_upscaler || _framesData[currentImageIndex].framebuffer.antialiasing != Renderer::Antialiasing::NoAA) {
        return _framesData[currentImageIndex].framebuffer.sampledSceneImage.imageView;
    }

    return _framesData[currentImageIndex].framebuffer.sceneImage.imageView;
}

} // Technique
} // Render
} // Vulkan
} // Graphics
} // lug
