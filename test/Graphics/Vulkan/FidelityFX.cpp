#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include <ffx_api_loader.h>
#include <ffx_upscale.h>
#include <vk/ffx_api_vk.h>

// The provider has its own device requirements. Keep this smoke test independent
// of the renderer until it actually uses FSR.
namespace {
struct Fixture {
    HMODULE module{};
    ffxFunctions api{};
    VkInstance instance{};
    VkDevice device{};
    ffxContext context{};

    ~Fixture() {
        if (context) api.DestroyContext(&context, nullptr);
        if (device) vkDestroyDevice(device, nullptr);
        if (instance) vkDestroyInstance(instance, nullptr);
        if (module) FreeLibrary(module);
    }
};

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "Failed: %s\n", #condition); return 1; } } while (false)

void diagnostic(uint32_t type, const wchar_t* message) {
    std::fprintf(stderr, "FSR diagnostic %u: %ls\n", type, message);
}
}

int wmain(int argc, wchar_t** argv) {
    ffxCreateBackendVKDesc backend{{FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK}};
    ffxCreateContextDescUpscale desc{{FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &backend.header}};
    Fixture f;
    CHECK(argc == 2);
    f.module = LoadLibraryW(argv[1]);
    CHECK(f.module);
    ffxLoadFunctions(&f.api, f.module);
    CHECK(f.api.CreateContext && f.api.DestroyContext && f.api.Query && f.api.Dispatch && f.api.Configure);

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_4;
    VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instanceInfo.pApplicationInfo = &app;
    CHECK(vkCreateInstance(&instanceInfo, nullptr, &f.instance) == VK_SUCCESS);

    uint32_t count{};
    CHECK(vkEnumeratePhysicalDevices(f.instance, &count, nullptr) == VK_SUCCESS && count);
    std::vector<VkPhysicalDevice> devices(count);
    CHECK(vkEnumeratePhysicalDevices(f.instance, &count, devices.data()) == VK_SUCCESS);
    for (auto gpu : devices) {
        VkPhysicalDeviceSubgroupProperties subgroup{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
        VkPhysicalDeviceProperties2 info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &subgroup};
        vkGetPhysicalDeviceProperties2(gpu, &info);
        if (info.properties.apiVersion < VK_API_VERSION_1_4) continue;
        if (!(subgroup.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT) ||
            !(subgroup.supportedOperations & VK_SUBGROUP_FEATURE_QUAD_BIT)) continue;

        VkPhysicalDeviceShaderFloat16Int8Features half{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES};
        VkPhysicalDeviceFeatures2 supported{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &half};
        vkGetPhysicalDeviceFeatures2(gpu, &supported);
        if (!supported.features.shaderInt16 || !half.shaderFloat16) continue;

        // SDK 1.1.4 resolves the KHR entry point even on Vulkan 1.4.
        const char* extension = VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME;
        CHECK(vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, nullptr) == VK_SUCCESS);
        std::vector<VkExtensionProperties> extensions(count);
        CHECK(vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, extensions.data()) == VK_SUCCESS);
        if (std::none_of(extensions.begin(), extensions.end(), [extension](const VkExtensionProperties& entry) {
            return std::strcmp(entry.extensionName, extension) == 0;
        })) continue;

        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, families.data());
        for (uint32_t i = 0; i < count; ++i) {
            if (!(families[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) continue;
            const float priority = 1.0f;
            VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, i, 1, &priority};

            VkPhysicalDeviceFeatures features{};
            features.shaderInt16 = VK_TRUE;
            half.shaderInt8 = VK_FALSE;
            VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &half, 0, 1, &queue, 0, nullptr, 1, &extension, &features};
            VkDevice candidate{};
            const VkResult result = vkCreateDevice(gpu, &deviceInfo, nullptr, &candidate);
            if (result != VK_SUCCESS) {
                std::fprintf(stderr, "Skipping %s: vkCreateDevice returned %d\n", info.properties.deviceName, result);
                break;
            }
            if (!vkGetDeviceProcAddr(candidate, "vkGetBufferMemoryRequirements2KHR")) {
                vkDestroyDevice(candidate, nullptr);
                break;
            }
            f.device = candidate;
            backend.vkPhysicalDevice = gpu;
            std::printf("GPU: %s\n", info.properties.deviceName);
            break;
        }
        if (f.device) break;
    }
    CHECK(f.device);
    backend.vkDevice = f.device;
    backend.vkDeviceProcAddr = vkGetDeviceProcAddr;
    desc.maxRenderSize = {1280, 720};
    desc.maxUpscaleSize = {1920, 1080};
    desc.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE | FFX_UPSCALE_ENABLE_DEBUG_CHECKING;
    desc.fpMessage = diagnostic;
    CHECK(f.api.CreateContext(&f.context, &desc.header, nullptr) == FFX_API_RETURN_OK && f.context);
    ffxQueryGetProviderVersion version{{FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION}};
    CHECK(f.api.Query(&f.context, &version.header) == FFX_API_RETURN_OK && version.versionName);
    std::printf("FSR provider: %s\n", version.versionName);
    CHECK(std::strcmp(version.versionName, "3.1.4") == 0);
    CHECK(f.api.DestroyContext(&f.context, nullptr) == FFX_API_RETURN_OK);
    f.context = nullptr;
    return 0;
}
