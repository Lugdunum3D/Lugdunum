#include <lug/Graphics/Vulkan/API/ComputePipeline.hpp>

#include <lug/Graphics/Vulkan/API/Device.hpp>
#include <lug/Graphics/Vulkan/API/ShaderModule.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace API {

ComputePipeline::~ComputePipeline() {
    if (_pipeline) {
        vkDestroyPipeline(static_cast<VkDevice>(_device), _pipeline, nullptr);
    }
}

bool ComputePipeline::init(const ShaderModule& shader, PipelineLayout&& layout) {
    if (_pipeline || layout.getDevice() != &_device) {
        return false;
    }

    VkComputePipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    info.stage.module = static_cast<VkShaderModule>(shader);
    info.stage.pName = "main";
    info.layout = static_cast<VkPipelineLayout>(layout);
    const auto result = vkCreateComputePipelines(static_cast<VkDevice>(_device), VK_NULL_HANDLE, 1, &info, nullptr, &_pipeline);
    if (result != VK_SUCCESS) {
        LUG_LOG.error("ComputePipeline: creation failed ({})", result);
        return false;
    }
    _layout = std::move(layout);
    return true;
}

} // API
} // Vulkan
} // Graphics
} // lug
