#pragma once

#include <lug/Graphics/Vulkan/Renderer.hpp>

#if defined(LUG_ENABLE_FSR)
#include <ffx_api_loader.h>
#include <ffx_upscale.h>
#include <vk/ffx_api_vk.h>
#endif

namespace lug {
namespace Graphics {
namespace Vulkan {

// Private to the Vulkan backend. The module and dispatch table belong to the
// device, while each view will own its own temporal context.
class FidelityFX {
public:
#if defined(LUG_ENABLE_FSR)
    static std::unique_ptr<FidelityFX> load(const PhysicalDeviceInfo& gpu);
    bool bind(const API::Device& device);
    ~FidelityFX() { FreeLibrary(_module); }
    FidelityFX(const FidelityFX&) = delete;
    FidelityFX& operator=(const FidelityFX&) = delete;

    static const FidelityFX* get(const Renderer& renderer) { return renderer._fidelityFX.get(); }
    ffxFunctions api{};
    ffxCreateBackendVKDesc backend{{FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK}};

private:
    explicit FidelityFX(HMODULE module) : _module(module) {}
    HMODULE _module;
#else
    static std::unique_ptr<FidelityFX> load(const PhysicalDeviceInfo&) { return nullptr; }
    bool bind(const API::Device&) { return false; }
#endif
};

} // Vulkan
} // Graphics
} // lug
