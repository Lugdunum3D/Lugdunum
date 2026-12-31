#pragma once

#include <lug/Graphics/Vulkan/API/PipelineLayout.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace API {

class ShaderModule;

class LUG_GRAPHICS_API ComputePipeline {
public:
    explicit ComputePipeline(const Device& device) : _device(device) {}
    ComputePipeline(const ComputePipeline&) = delete;
    ComputePipeline& operator=(const ComputePipeline&) = delete;
    ~ComputePipeline();

    bool init(const ShaderModule& shader, PipelineLayout&& layout);
    const PipelineLayout& getLayout() const { return _layout; }
    explicit operator VkPipeline() const { return _pipeline; }

private:
    const Device& _device;
    PipelineLayout _layout;
    VkPipeline _pipeline{VK_NULL_HANDLE};
};

} // API
} // Vulkan
} // Graphics
} // lug
