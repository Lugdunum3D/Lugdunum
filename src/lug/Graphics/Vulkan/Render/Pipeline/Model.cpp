#include <lug/Graphics/Vulkan/Render/Pipeline.hpp>

#include <memory>

#include <lug/Graphics/Render/Mesh.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DescriptorSetLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/GraphicsPipeline.hpp>
#include <lug/Graphics/Vulkan/API/Builder/PipelineLayout.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ShaderModule.hpp>
#include <lug/Graphics/Vulkan/Render/ForwardTargets.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Exception.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

bool Pipeline::initModel() {
    Pipeline::Id::Model::PrimitivePart primitivePart = _id.getModelPrimitivePart();
    Pipeline::Id::Model::MaterialPart materialPart = _id.getModelMaterialPart();
    Pipeline::Id::Model::ExtraPart extraPart = _id.getModelExtraPart();

    API::Builder::GraphicsPipeline graphicsPipelineBuilder(_renderer.getDevice());

    // Set shaders state
    {
        // Vertex shader
        {
            std::vector<uint32_t> shaderCode{};

            try {
                shaderCode = Pipeline::ShaderBuilder::buildShader(
                    _renderer.getInfo().shadersRoot,
                    _renderer.getInfo().renderTechnique,
                    Pipeline::ShaderBuilder::Type::Vertex,
                    _id
                );
            } catch(const System::Exception& e) {
                LUG_LOG.error("{}", e.what());
                return false;
            }

            if (!graphicsPipelineBuilder.setShaderFromData(VK_SHADER_STAGE_VERTEX_BIT, "main", shaderCode)) {
                LUG_LOG.error("Vulkan::Render::Pipeline: Can't create vertex shader.");
                return false;
            }
        }

        // Frament shader
        {
            std::vector<uint32_t> shaderCode{};

            try {
                shaderCode = Pipeline::ShaderBuilder::buildShader(
                    _renderer.getInfo().shadersRoot,
                    _renderer.getInfo().renderTechnique,
                    Pipeline::ShaderBuilder::Type::Fragment,
                    _id, _renderer.usesShadowComparison()
                );
            } catch(const System::Exception& e) {
                LUG_LOG.error("{}", e.what());
                return false;
            }

            if (!graphicsPipelineBuilder.setShaderFromData(VK_SHADER_STAGE_FRAGMENT_BIT, "main", shaderCode)) {
                LUG_LOG.error("Vulkan::Render::Pipeline: Can't create fragment shader.");
                return false;
            }
        }
    }

    // Set vertex input state
    {
        // We always have position
        auto positionBinding = graphicsPipelineBuilder.addInputBinding(sizeof(Math::Vec3f), VK_VERTEX_INPUT_RATE_VERTEX);
        positionBinding.addAttributes(VK_FORMAT_R32G32B32_SFLOAT, 0);

        // We always have normal
        auto normalBinding = graphicsPipelineBuilder.addInputBinding(sizeof(Math::Vec3f), VK_VERTEX_INPUT_RATE_VERTEX);
        normalBinding.addAttributes(VK_FORMAT_R32G32B32_SFLOAT, 0);

        // Set vertex data attributes for dynamic attributes
        if (primitivePart.tangentVertexData) {
            auto tangentBinding = graphicsPipelineBuilder.addInputBinding(sizeof(Math::Vec4f), VK_VERTEX_INPUT_RATE_VERTEX);
            tangentBinding.addAttributes(VK_FORMAT_R32G32B32A32_SFLOAT, 0);
        }

        for (uint8_t i = 0; i < primitivePart.countTexCoord; ++i) {
            auto uvBinding = graphicsPipelineBuilder.addInputBinding(sizeof(Math::Vec2f), VK_VERTEX_INPUT_RATE_VERTEX);
            uvBinding.addAttributes(VK_FORMAT_R32G32_SFLOAT, 0);
        }

        for (uint8_t i = 0; i < primitivePart.countColor; ++i) {
            auto uvBinding = graphicsPipelineBuilder.addInputBinding(sizeof(Math::Vec4f), VK_VERTEX_INPUT_RATE_VERTEX);
            uvBinding.addAttributes(VK_FORMAT_R32G32B32A32_SFLOAT, 0);
        }
    }

    // Set input assembly state
    switch(static_cast<Render::Mesh::PrimitiveSet::Mode>(primitivePart.primitiveMode)) {
        case Render::Mesh::PrimitiveSet::Mode::Points:
            graphicsPipelineBuilder.setInputAssemblyInfo(VK_PRIMITIVE_TOPOLOGY_POINT_LIST, false);
            break;
        case Render::Mesh::PrimitiveSet::Mode::Lines:
            graphicsPipelineBuilder.setInputAssemblyInfo(VK_PRIMITIVE_TOPOLOGY_LINE_LIST, false);
            break;
        case Render::Mesh::PrimitiveSet::Mode::LineStrip:
            graphicsPipelineBuilder.setInputAssemblyInfo(VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, false);
            break;
        case Render::Mesh::PrimitiveSet::Mode::Triangles:
            graphicsPipelineBuilder.setInputAssemblyInfo(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, false);
            break;
        case Render::Mesh::PrimitiveSet::Mode::TriangleStrip:
            graphicsPipelineBuilder.setInputAssemblyInfo(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, false);
            break;
        case Render::Mesh::PrimitiveSet::Mode::TriangleFan:
            graphicsPipelineBuilder.setInputAssemblyInfo(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN, false);
            break;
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
        /* scissor.offset */ {0, 0},
        /* scissor.extent */ {0, 0}
    };

    auto viewportState = graphicsPipelineBuilder.getViewportState();
    viewportState.addViewport(viewport);
    viewportState.addScissor(scissor);

    // Set rasterization state
    auto rasterizationState = graphicsPipelineBuilder.getRasterizationState();
    rasterizationState.setCullMode(materialPart.doubleSided ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);

    // Set depth stencil state
    auto depthStencilState = graphicsPipelineBuilder.getDepthStencilState();
    depthStencilState.enableDepthTest(VK_COMPARE_OP_LESS_OR_EQUAL);
    depthStencilState.enableDepthWrite();

    // Set color blend state
    const VkPipelineColorBlendAttachmentState colorBlendAttachment{
        /* colorBlendAttachment.blendEnable */ VK_TRUE,
        /* colorBlendAttachment.srcColorBlendFactor */ VK_BLEND_FACTOR_ONE,
        /* colorBlendAttachment.dstColorBlendFactor */ VK_BLEND_FACTOR_CONSTANT_COLOR,
        /* colorBlendAttachment.colorBlendOp */ VK_BLEND_OP_ADD,
        /* colorBlendAttachment.srcAlphaBlendFactor */ VK_BLEND_FACTOR_ONE,
        /* colorBlendAttachment.dstAlphaBlendFactor */ VK_BLEND_FACTOR_CONSTANT_COLOR,
        /* colorBlendAttachment.alphaBlendOp */ VK_BLEND_OP_ADD,
        /* colorBlendAttachment.colorWriteMask */ VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
    };

    auto colorBlendState = graphicsPipelineBuilder.getColorBlendState();
    // Skybox color blend
    colorBlendState.addAttachment(colorBlendAttachment);
    // Scene color color blend
    colorBlendState.addAttachment(colorBlendAttachment);
    // Glow color blend
    colorBlendState.addAttachment(colorBlendAttachment);


    // Set dynamic states
    graphicsPipelineBuilder.setDynamicStates({
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
        VK_DYNAMIC_STATE_BLEND_CONSTANTS
    });

    // Set pipeline layout
    {
        VkResult result{VK_SUCCESS};
        std::vector<API::DescriptorSetLayout> descriptorSetLayouts(3);
        API::Builder::DescriptorSetLayout descriptorSetLayoutBuilder(_renderer.getDevice());

        // Bindings set 0 : Camera uniform buffer (V/F)
        {
            // Camera uniform buffer
            const VkDescriptorSetLayoutBinding cameraBinding{
                /* binding.binding */ 0,
                /* binding.descriptorType */ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                /* binding.descriptorCount */ 1,
                /* binding.stageFlags */ VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                /* binding.pImmutableSamplers */ nullptr
            };
            // Bloom options uniform buffer
            const VkDescriptorSetLayoutBinding bloomBinding{
                /* binding.binding */ 1,
                /* binding.descriptorType */ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                /* binding.descriptorCount */ 1,
                /* binding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                /* binding.pImmutableSamplers */ nullptr
            };

            descriptorSetLayoutBuilder.setBindings({cameraBinding, bloomBinding});
            if (!descriptorSetLayoutBuilder.build(descriptorSetLayouts[0], &result)) {
                LUG_LOG.error("Vulkan::Render::Pipeline: Can't create pipeline descriptor sets layout 0: {}", result);
                return false;
            }
        }

        // Set 1: light batch, directional shadow parameters and sampled depth (F)
        {
            const std::vector<VkDescriptorSetLayoutBinding> bindings{
                // Light array uniform buffer
                {
                    /* binding.binding */ 0,
                    /* binding.descriptorType */ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                    /* binding.descriptorCount */ 1,
                    /* binding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                    /* binding.pImmutableSamplers */ nullptr
                },
                {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}
            };

            descriptorSetLayoutBuilder.setBindings(bindings);
            if (!descriptorSetLayoutBuilder.build(descriptorSetLayouts[1], &result)) {
                LUG_LOG.error("Vulkan::Render::Pipeline: Can't create pipeline descriptor sets layout 1: {}", result);
                return false;
            }
        }

        // Bindings set 2 : Material uniform buffer (F)
        {
            const VkDescriptorSetLayoutBinding materialBinding{
                /* materialBinding.binding */ 0,
                /* materialBinding.descriptorType */ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                /* materialBinding.descriptorCount */ 1,
                /* materialBinding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                /* materialBinding.pImmutableSamplers */ nullptr
            };

            descriptorSetLayoutBuilder.setBindings({materialBinding});
            if (!descriptorSetLayoutBuilder.build(descriptorSetLayouts[2], &result)) {
                LUG_LOG.error("Vulkan::Render::Pipeline: Can't create pipeline descriptor sets layout 2: {}", result);
                return false;
            }
        }

        // Binding set 3 : Material Samplers (F)
        {
            std::vector<VkDescriptorSetLayoutBinding> bindings = {};

            // Set binding for samples of the material
            uint8_t binding = 0;

            if (materialPart.baseColorInfo != 0b11) {
                const VkDescriptorSetLayoutBinding textureBinding = {
                    /* textureBinding.binding */ binding++,
                    /* textureBinding.descriptorType */ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    /* textureBinding.descriptorCount */ 1,
                    /* textureBinding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                    /* textureBinding.pImmutableSamplers */ nullptr
                };

                bindings.push_back(std::move(textureBinding));
            }

            if (materialPart.metallicRoughnessInfo != 0b11) {
                const VkDescriptorSetLayoutBinding textureBinding = {
                    /* textureBinding.binding */ binding++,
                    /* textureBinding.descriptorType */ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    /* textureBinding.descriptorCount */ 1,
                    /* textureBinding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                    /* textureBinding.pImmutableSamplers */ nullptr
                };

                bindings.push_back(std::move(textureBinding));
            }

            if (materialPart.normalInfo != 0b11) {
                const VkDescriptorSetLayoutBinding textureBinding = {
                    /* textureBinding.binding */ binding++,
                    /* textureBinding.descriptorType */ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    /* textureBinding.descriptorCount */ 1,
                    /* textureBinding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                    /* textureBinding.pImmutableSamplers */ nullptr
                };

                bindings.push_back(std::move(textureBinding));
            }

            if (materialPart.occlusionInfo != 0b11) {
                const VkDescriptorSetLayoutBinding textureBinding = {
                    /* textureBinding.binding */ binding++,
                    /* textureBinding.descriptorType */ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    /* textureBinding.descriptorCount */ 1,
                    /* textureBinding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                    /* textureBinding.pImmutableSamplers */ nullptr
                };

                bindings.push_back(std::move(textureBinding));
            }

            if (materialPart.emissiveInfo != 0b11) {
                const VkDescriptorSetLayoutBinding textureBinding = {
                    /* textureBinding.binding */ binding++,
                    /* textureBinding.descriptorType */ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    /* textureBinding.descriptorCount */ 1,
                    /* textureBinding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                    /* textureBinding.pImmutableSamplers */ nullptr
                };

                bindings.push_back(std::move(textureBinding));
            }

            if (extraPart.irradianceMapInfo) {
                const VkDescriptorSetLayoutBinding textureBinding = {
                    /* textureBinding.binding */ binding++,
                    /* textureBinding.descriptorType */ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    /* textureBinding.descriptorCount */ 1,
                    /* textureBinding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                    /* textureBinding.pImmutableSamplers */ nullptr
                };

                bindings.push_back(std::move(textureBinding));
            }

            if (extraPart.prefilteredMapInfo) {
                // BRDF LUT
                {
                    const VkDescriptorSetLayoutBinding textureBinding = {
                        /* textureBinding.binding */ binding++,
                        /* textureBinding.descriptorType */ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                        /* textureBinding.descriptorCount */ 1,
                        /* textureBinding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                        /* textureBinding.pImmutableSamplers */ nullptr
                    };

                    bindings.push_back(std::move(textureBinding));
                }

                // Prefiltered Map
                {
                    const VkDescriptorSetLayoutBinding textureBinding = {
                        /* textureBinding.binding */ binding++,
                        /* textureBinding.descriptorType */ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                        /* textureBinding.descriptorCount */ 1,
                        /* textureBinding.stageFlags */ VK_SHADER_STAGE_FRAGMENT_BIT,
                        /* textureBinding.pImmutableSamplers */ nullptr
                    };

                    bindings.push_back(std::move(textureBinding));
                }
            }

            if (bindings.size() > 0) {
                descriptorSetLayouts.resize(4);

                descriptorSetLayoutBuilder.setBindings(bindings);
                if (!descriptorSetLayoutBuilder.build(descriptorSetLayouts[3], &result)) {
                    LUG_LOG.error("Vulkan::Render::Pipeline: Can't create pipeline descriptor sets layout 3: {}", result);
                    return false;
                }
            }
        }

        // Model transformation
        const VkPushConstantRange pushConstant{
            /* pushConstant.stageFlags */ VK_SHADER_STAGE_VERTEX_BIT,
            /* pushConstant.offset */ 0,
            /* pushConstant.size */ sizeof(Math::Mat4x4f)
        };

        API::Builder::PipelineLayout pipelineLayoutBuilder(_renderer.getDevice());

        pipelineLayoutBuilder.setPushConstants({pushConstant});
        pipelineLayoutBuilder.setDescriptorSetLayouts(std::move(descriptorSetLayouts));

        API::PipelineLayout pipelineLayout;
        if (!pipelineLayoutBuilder.build(pipelineLayout, &result)) {
            LUG_LOG.error("Vulkan::Render::Pipeline: Can't create pipeline layout: {}", result);
            return false;
        }

        graphicsPipelineBuilder.setPipelineLayout(std::move(pipelineLayout));
    }

    const auto aa = static_cast<Renderer::Antialiasing>(extraPart.antialiasing);
    const auto& targets = _renderer.getRenderWindow()->getForwardTargets();
    if (!targets.configurePipeline(_renderer.getDevice(), graphicsPipelineBuilder, aa, VK_IMAGE_LAYOUT_UNDEFINED)) {
        return false;
    }

    VkResult result{VK_SUCCESS};
    if (!graphicsPipelineBuilder.build(_pipeline, &result)) {
        LUG_LOG.error("Vulkan::Render::Pipeline: Can't create pipeline: {}", result);
        return false;
    }

    return true;
}

} // Render
} // Vulkan
} // Graphics
} // lug
