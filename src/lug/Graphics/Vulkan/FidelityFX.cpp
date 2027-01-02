#include "FidelityFX.hpp"

#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

std::unique_ptr<FidelityFX> FidelityFX::load(const PhysicalDeviceInfo& gpu) {
    VkPhysicalDeviceSubgroupProperties subgroup{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
    VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &subgroup};
    vkGetPhysicalDeviceProperties2(gpu.handle, &properties);
    VkPhysicalDeviceShaderFloat16Int8Features half{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES};
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &half};
    vkGetPhysicalDeviceFeatures2(gpu.handle, &features);

    // FSR writes the app-provided image through an untyped storage binding.
    VkFormatProperties3 flags{VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3};
    VkFormatProperties2 format{VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, &flags};
    vkGetPhysicalDeviceFormatProperties2(gpu.handle, VK_FORMAT_R16G16B16A16_SFLOAT, &format);
    constexpr auto required = VK_FORMAT_FEATURE_2_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_2_STORAGE_WRITE_WITHOUT_FORMAT_BIT;
    if ((flags.optimalTilingFeatures & required) != required) {
        LUG_LOG.info("FSR unavailable: missing RGBA16F storage image support");
        return nullptr;
    }

    if (!gpu.features.shaderInt16 || !half.shaderFloat16 || !gpu.features.shaderStorageImageExtendedFormats ||
        !(subgroup.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT) ||
        !(subgroup.supportedOperations & VK_SUBGROUP_FEATURE_QUAD_BIT) ||
        !gpu.containsExtension(VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME)) {
        LUG_LOG.info("FSR unavailable on {}: requires shaderInt16, shaderFloat16, extended storage formats, compute quad operations and VK_KHR_get_memory_requirements2", gpu.properties.deviceName);
        return nullptr;
    }

    // Resolve only the provider deployed beside the executable, independent of the working directory.
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, &path[0], static_cast<DWORD>(path.size()));
    if (!length || length == path.size()) {
        LUG_LOG.warn("FSR unavailable: could not locate executable");
        return nullptr;
    }
    path.resize(length);
    path.resize(path.find_last_of(L"\\/") + 1);
    path += L"amd_fidelityfx_vk.dll";
    const auto module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) {
        LUG_LOG.warn("FSR unavailable: cannot load amd_fidelityfx_vk.dll beside executable (Windows error {})", GetLastError());
        return nullptr;
    }

    std::unique_ptr<FidelityFX> provider(new FidelityFX(module));
    auto& api = provider->api;
    ffxLoadFunctions(&api, module);
    if (!api.CreateContext || !api.DestroyContext || !api.Query || !api.Dispatch || !api.Configure) {
        LUG_LOG.warn("FSR unavailable: incomplete FidelityFX API");
        return nullptr;
    }
    return provider;
}

bool FidelityFX::bind(const API::Device& device) {
    // SDK 1.1.4 resolves the KHR entry point even on Vulkan 1.4.
    if (!device.getProcAddr<PFN_vkGetBufferMemoryRequirements2KHR>("vkGetBufferMemoryRequirements2KHR")) {
        LUG_LOG.warn("FSR unavailable: missing vkGetBufferMemoryRequirements2KHR");
        return false;
    }
    backend.vkPhysicalDevice = device.getPhysicalDeviceInfo()->handle;
    backend.vkDevice = static_cast<VkDevice>(device);
    backend.vkDeviceProcAddr = vkGetDeviceProcAddr;
    return true;
}

} // Vulkan
} // Graphics
} // lug
