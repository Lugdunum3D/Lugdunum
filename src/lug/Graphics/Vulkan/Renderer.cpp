#include <lug/Graphics/Vulkan/Renderer.hpp>
#include "FidelityFX.hpp"

#include <algorithm>
#include <lug/Graphics/Graphics.hpp>
#include <lug/Graphics/Vulkan/API/ComputePipeline.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Device.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Instance.hpp>
#include <lug/Graphics/Vulkan/API/RTTI/Enum.hpp>
#include <lug/Graphics/Vulkan/Requirements/Core.hpp>
#include <lug/Graphics/Vulkan/Requirements/Requirements.hpp>
#include <lug/Graphics/Vulkan/Render/ShadowMapPass.hpp>
#include <lug/Graphics/Vulkan/Render/Technique/Forward.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/Math/Geometry/Transform.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

const std::unordered_map<Module::Type, Renderer::Requirements> Renderer::modulesRequirements = {
#define LUG_INIT_GRAPHICS_MODULES_REQUIREMENTS(name)                                  \
    {                                                                                 \
        Module::Type::name, ::lug::Graphics::Vulkan::Requirements::name::requirements \
    },

    LUG_GRAPHICS_MODULES(LUG_INIT_GRAPHICS_MODULES_REQUIREMENTS)

#undef LUG_INIT_GRAPHICS_MODULES_REQUIREMENTS
};

static constexpr uint32_t requiredApiVersion = VK_API_VERSION_1_4;
static constexpr VkQueueFlags graphicsQueueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;

static bool supportsApi(uint32_t version) {
    return VK_API_VERSION_VARIANT(version) == 0 && version >= requiredApiVersion;
}

static VKAPI_ATTR VkBool32 VKAPI_CALL debugReportCallback(
    VkDebugReportFlagsEXT flags,
    VkDebugReportObjectTypeEXT /*objType*/,
    uint64_t /*obj*/,
    size_t /*location*/,
    int32_t /*code*/,
    const char* layerPrefix,
    const char* msg,
    void* /*userData*/) {

    // Convert VkDebugReportFlagsEXT to System::Logger::Level
    System::Logger::Level level = System::Logger::Level::Off;

    if (flags & VK_DEBUG_REPORT_ERROR_BIT_EXT) {
        level = System::Logger::Level::Error;
    } else if (flags & VK_DEBUG_REPORT_WARNING_BIT_EXT || flags & VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT) {
        level = System::Logger::Level::Warning;
    } else if (flags & VK_DEBUG_REPORT_INFORMATION_BIT_EXT) {
        level = System::Logger::Level::Info;
    } else if (flags & VK_DEBUG_REPORT_DEBUG_BIT_EXT) {
        level = System::Logger::Level::Debug;
    }

    LUG_LOG.log(level, "DebugReport: {}: {}", layerPrefix, msg);

    return VK_FALSE;
}

Renderer::Renderer(Graphics& graphics) : ::lug::Graphics::Renderer(graphics, Renderer::Type::Vulkan) {}

Renderer::~Renderer() {
    destroy();
}

Render::Technique::ForwardPools& Renderer::getForwardPools() {
    if (!_forwardPools) {
        _forwardPools = std::make_unique<Render::Technique::ForwardPools>(*this);
    }
    return *_forwardPools;
}

float Renderer::getTextureAnisotropy() const {
    if (!_loadedDeviceFeatures.samplerAnisotropy) return 1.0f;
    return std::min(std::max(1.0f, _preferences.textureAnisotropy), _physicalDeviceInfo->properties.limits.maxSamplerAnisotropy);
}

void Renderer::destroyDevice() {
    _coveragePipeline.reset();
    _mipmapPipeline.reset();
    _forwardPools.reset();
    _skyBoxMesh = nullptr;
    _brdfLut = nullptr;
    _resourceManager.reset();
    _pipelines.clear();

    _descriptorSetAllocator.destroy();
    _fidelityFX.reset();
    _device.destroy();
}

void Renderer::destroy() {
    _window.reset();
    destroyDevice();

    // Destroy the report callback if necessary
    {
        if (isInstanceExtensionLoaded(VK_EXT_DEBUG_REPORT_EXTENSION_NAME)) {
            auto vkDestroyDebugReportCallbackEXT = _instance.getProcAddr<PFN_vkDestroyDebugReportCallbackEXT>("vkDestroyDebugReportCallbackEXT");

            if (vkDestroyDebugReportCallbackEXT) {
                vkDestroyDebugReportCallbackEXT(static_cast<VkInstance>(_instance), _debugReportCallback, nullptr);
            }
        }
    }

    _instance.destroy();
    _loader.unload();
}

bool Renderer::beginInit(const std::string& appName, const Core::Version& appVersion, const Renderer::InitInfo& initInfo) {
    _initInfo = initInfo;
    _displayMode = _initInfo.displayMode;
    _antialiasing = _initInfo.antialiasing;
    _bloomEnabled = _initInfo.bloomEnabled;
    if (hasMotionVectors() && (_antialiasing != Antialiasing::NoAA || _bloomEnabled)) {
        LUG_LOG.error("Temporal rendering requires single-sample rendering and bloom disabled");
        return false;
    }
    _bloomOptions = _initInfo.bloomOptions;

    if (!initInstance(appName, appVersion)) {
        LUG_LOG.error("RendererVulkan: Can't init the instance");
        return false;
    }

    return true;
}

bool Renderer::finishInit() {
    // Is it a second time finishInit?
    if (static_cast<VkDevice>(_device)) {
        _device.waitIdle();

        // Destroy the render part of the window
        if (_window) {
            _window->destroyRender();
        }

        destroyDevice();
    }

    if (!initDevice()) {
        LUG_LOG.error("RendererVulkan: Can't init the device");
        return false;
    }

    // Pipelines are cached per device. Choose the GLSL sampler type once for its lifetime.
    _shadowComparison = Render::ShadowMapPass::supportsComparison(*this);
    if (!_shadowComparison) {
        LUG_LOG.warn("No depth format guarantees bilinear filtering. Using manual hard shadows.");
    }

    VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 gpu{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
    vkGetPhysicalDeviceProperties2(_physicalDeviceInfo->handle, &gpu);
    const auto version = gpu.properties.apiVersion;
    LUG_LOG.info("Vulkan 1.4: {} (API {}.{}.{}, {} {})", gpu.properties.deviceName,
                 VK_API_VERSION_MAJOR(version), VK_API_VERSION_MINOR(version), VK_API_VERSION_PATCH(version),
                 driver.driverName, driver.driverInfo);

    _resourceManager = std::make_unique<::lug::Graphics::ResourceManager>(*this);

    return true;
}

bool Renderer::initInstance(const std::string& appName, const Core::Version& appVersion) {
    VkResult result{VK_SUCCESS};

    // Load vulkan core functions
    {
        if (!_loader.loadCoreFunctions()) {
            LUG_LOG.error("RendererVulkan: Can't load core vulkan functions");
            return false;
        }
    }

    // The entry point is absent on 1.0 loaders. Check the loader independently of each GPU.
    const auto enumerateVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion"));
    uint32_t loaderVersion = VK_API_VERSION_1_0;
    if (enumerateVersion) {
        result = enumerateVersion(&loaderVersion);
        if (result != VK_SUCCESS) {
            LUG_LOG.error("RendererVulkan: Can't query the Vulkan loader version: {}", result);
            return false;
        }
    }
    if (!supportsApi(loaderVersion)) {
        LUG_LOG.error("Vulkan 1.4 required, loader reports {}.{}.{}",
                      VK_API_VERSION_MAJOR(loaderVersion), VK_API_VERSION_MINOR(loaderVersion), VK_API_VERSION_PATCH(loaderVersion));
        return false;
    }

    // Load instance properties
    {
        // Load instance extensions
        {
            uint32_t extensionsCount = 0;
            result = vkEnumerateInstanceExtensionProperties(nullptr, &extensionsCount, nullptr);

            if (result != VK_SUCCESS) {
                LUG_LOG.error("RendererVulkan: Can't enumerate instance extensions: {}", result);
                return false;
            }

            _instanceInfo.extensions.resize(extensionsCount);
            result = vkEnumerateInstanceExtensionProperties(nullptr, &extensionsCount, _instanceInfo.extensions.data());

            if (result != VK_SUCCESS) {
                LUG_LOG.error("RendererVulkan: Can't enumerate instance extensions: {}", result);
                return false;
            }
        }

        // Load instance layers
        {
            uint32_t layersCount = 0;
            result = vkEnumerateInstanceLayerProperties(&layersCount, nullptr);

            if (result != VK_SUCCESS) {
                LUG_LOG.error("RendererVulkan: Can't enumerate instance layers: {}", result);
                return false;
            }

            _instanceInfo.layers.resize(layersCount);
            result = vkEnumerateInstanceLayerProperties(&layersCount, _instanceInfo.layers.data());

            if (result != VK_SUCCESS) {
                LUG_LOG.error("RendererVulkan: Can't enumerate instance layers: {}", result);
                return false;
            }
        }
    }

    // Create instance
    {
        // Check which layers / extensions to load for modules
        if (!checkRequirementsInstance(_graphics.getLoadedMandatoryModules())) {
            return false;
        }

        checkRequirementsInstance(_graphics.getLoadedOptionalModules());

        // Build the instance
        API::Builder::Instance instanceBuilder;

        instanceBuilder.setApplicationInfo(appName, appVersion);
        instanceBuilder.setEngineInfo(LUG_NAME, {LUG_VERSION_MAJOR, LUG_VERSION_MINOR, LUG_VERSION_PATCH});
        instanceBuilder.setRequiredVulkanVersion(Core::Version::fromInt(requiredApiVersion));

        instanceBuilder.setLayers(_loadedInstanceLayers);
        instanceBuilder.setExtensions(_loadedInstanceExtensions);

        if (!instanceBuilder.build(_instance, &result)) {
            LUG_LOG.error("RendererVulkan: Can't create the instance: {}", result);
            return false;
        }

    }

    // Create report callback if necessary
    {
        if (isInstanceExtensionLoaded(VK_EXT_DEBUG_REPORT_EXTENSION_NAME)) {
            VkDebugReportCallbackCreateInfoEXT createInfo = {};
            createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT;
            // We don't want VK_DEBUG_REPORT_INFORMATION_BIT_EXT and not VK_DEBUG_REPORT_DEBUG_BIT_EXT
            createInfo.flags = VK_DEBUG_REPORT_WARNING_BIT_EXT | VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT | VK_DEBUG_REPORT_ERROR_BIT_EXT;
            createInfo.pfnCallback = debugReportCallback;

            auto vkCreateDebugReportCallbackEXT = _instance.getProcAddr<PFN_vkCreateDebugReportCallbackEXT>("vkCreateDebugReportCallbackEXT");

            if (vkCreateDebugReportCallbackEXT) {
                vkCreateDebugReportCallbackEXT(static_cast<VkInstance>(_instance), &createInfo, nullptr, &_debugReportCallback);
            } else {
                LUG_LOG.warn("RendererVulkan: Can't load function vkCreateDebugReportCallbackEXT");
            }
        }
    }

    // Load vulkan instance functions
    {
        if (!_loader.loadInstanceFunctions(_instance)) {
            LUG_LOG.error("RendererVulkan: Can't load instance vulkan functions");
            return false;
        }
    }

    // Load physical devices information
    {
        uint32_t physicalDevicesCount = 0;
        result = vkEnumeratePhysicalDevices(static_cast<VkInstance>(_instance), &physicalDevicesCount, nullptr);

        if (result != VK_SUCCESS) {
            LUG_LOG.error("RendererVulkan: Can't enumerate physical devices: {}", result);
            return false;
        }

        std::vector<VkPhysicalDevice> physicalDevices(physicalDevicesCount);
        result = vkEnumeratePhysicalDevices(static_cast<VkInstance>(_instance), &physicalDevicesCount, physicalDevices.data());

        if (result != VK_SUCCESS) {
            LUG_LOG.error("RendererVulkan: Can't enumerate physical devices: {}", result);
            return false;
        }

        _physicalDeviceInfos.resize(physicalDevicesCount);
        for (uint32_t idx = 0; idx < physicalDevicesCount; ++idx) {
            auto& gpu = _physicalDeviceInfos[idx];
            gpu.handle = physicalDevices[idx];
            // A 1.4 loader can also enumerate older devices.
            vkGetPhysicalDeviceProperties(gpu.handle, &gpu.properties);
            if (!supportsApi(gpu.properties.apiVersion)) continue;

            VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
            vkGetPhysicalDeviceFeatures2(gpu.handle, &features);
            gpu.features = features.features;

            // Load queue families
            {
                uint32_t queueFamilyCount = 0;
                vkGetPhysicalDeviceQueueFamilyProperties(physicalDevices[idx], &queueFamilyCount, nullptr);

                _physicalDeviceInfos[idx].queueFamilies.resize(queueFamilyCount);
                vkGetPhysicalDeviceQueueFamilyProperties(physicalDevices[idx], &queueFamilyCount, _physicalDeviceInfos[idx].queueFamilies.data());
            }

            vkGetPhysicalDeviceMemoryProperties(physicalDevices[idx], &(_physicalDeviceInfos[idx].memoryProperties));

            // Load device extensions
            {
                uint32_t extensionsCount = 0;
                result = vkEnumerateDeviceExtensionProperties(physicalDevices[idx], nullptr, &extensionsCount, nullptr);

                if (result != VK_SUCCESS) {
                    LUG_LOG.error("RendererVulkan: Can't enumerate device extensions: {}", result);
                    return false;
                }

                _physicalDeviceInfos[idx].extensions.resize(extensionsCount);
                result = vkEnumerateDeviceExtensionProperties(physicalDevices[idx], nullptr, &extensionsCount, _physicalDeviceInfos[idx].extensions.data());

                if (result != VK_SUCCESS) {
                    LUG_LOG.error("RendererVulkan: Can't enumerate device extensions: {}", result);
                    return false;
                }
            }

            // Load images formats properties
            {
#define LUG_LOAD_IMAGE_FORMAT_PROPERTIES(formatEnum) \
    vkGetPhysicalDeviceFormatProperties(physicalDevices[idx], formatEnum, &_physicalDeviceInfos[idx].formatProperties[formatEnum]);
                LUG_VULKAN_FORMAT(LUG_LOAD_IMAGE_FORMAT_PROPERTIES)
#undef LUG_LOAD_IMAGE_FORMAT_PROPERTIES
            }

            // TODO: Get additional informations (images properties, etc)
        }
    }

    return true;
}

bool Renderer::initDevice() {
    _loadedDeviceExtensions.clear();
    _loadedDeviceFeatures = {};
    VkResult result{VK_SUCCESS};

    const auto compatible = [&](const PhysicalDeviceInfo& gpu) {
        const auto version = gpu.properties.apiVersion;
        if (!supportsApi(version)) {
            LUG_LOG.warn("Skipping {}: Vulkan 1.4 required, device reports {}.{}.{} (variant {})", gpu.properties.deviceName,
                         VK_API_VERSION_MAJOR(version), VK_API_VERSION_MINOR(version), VK_API_VERSION_PATCH(version),
                         VK_API_VERSION_VARIANT(version));
            return false;
        }

        int8_t family;
        if (!gpu.containsQueueFlags(graphicsQueueFlags, family)) {
            LUG_LOG.warn("Skipping {}: no queue family supports both graphics and compute", gpu.properties.deviceName);
            return false;
        }
        return checkRequirementsDevice(gpu, _graphics.getLoadedMandatoryModules(), false, false);
    };

    _physicalDeviceInfo = nullptr;
    if (_preferences.device) {
        if (!compatible(*_preferences.device)) {
            LUG_LOG.error("RendererVulkan: Requested device is incompatible");
            return false;
        }
        _physicalDeviceInfo = _preferences.device;
    } else {
        for (auto& gpu : _physicalDeviceInfos) {
            if (!compatible(gpu)) continue;
            if (!_physicalDeviceInfo) _physicalDeviceInfo = &gpu;
            if (gpu.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
                _physicalDeviceInfo = &gpu;
                break;
            }
        }
        if (!_physicalDeviceInfo) {
            LUG_LOG.error("RendererVulkan: No compatible Vulkan 1.4 device with a graphics + compute queue");
            return false;
        }
    }

    checkRequirementsDevice(*_physicalDeviceInfo, _graphics.getLoadedMandatoryModules(), true, true);
    checkRequirementsDevice(*_physicalDeviceInfo, _graphics.getLoadedOptionalModules(), true, false);

    // FSR is optional on the selected GPU. Never use it to override the user's device choice.
    auto provider = FidelityFX::load(*_physicalDeviceInfo);
    if (provider) {
        _loadedDeviceFeatures.shaderInt16 = VK_TRUE;
        _loadedDeviceFeatures.shaderStorageImageExtendedFormats = VK_TRUE;
        if (!isDeviceExtensionLoaded(VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME)) {
            _loadedDeviceExtensions.push_back(VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME);
        }
    }

    // Create device
    {
        // Build the device
        API::Builder::Device deviceBuilder(*_physicalDeviceInfo);

        deviceBuilder.setExtensions(_loadedDeviceExtensions);
        deviceBuilder.setFeatures(_loadedDeviceFeatures);
        deviceBuilder.setShaderFloat16(provider != nullptr);

        // Texture uploads, mip generation and sampling share a queue family.
        if (!deviceBuilder.addQueues(graphicsQueueFlags, {"queue_graphics"}) ||
            !deviceBuilder.addQueues(VK_QUEUE_TRANSFER_BIT, {"queue_transfer"})) {
            LUG_LOG.error("RendererVulkan: Can't assign graphics + compute and transfer queues");
            return false;
        }

        if (!deviceBuilder.build(_device, &result)) {
            LUG_LOG.error("RendererVulkan: Can't create the device: {}", result);
            return false;
        }
    }

    // Load vulkan device functions
    {
        if (!_loader.loadDeviceFunctions(_device)) {
            LUG_LOG.error("RendererVulkan: Can't load device vulkan functions");
            return false;
        }
    }

    if (provider && provider->bind(_device)) {
        _fidelityFX = std::move(provider);
    }
    if (usesTemporalUpscaling() && !isFsrSupported()) {
        LUG_LOG.error("Temporal Quality requires LUG_ENABLE_FSR=ON, the provider DLL and a supported GPU");
        return false;
    }

    return true;
}

bool Renderer::checkRequirementsInstance(const std::set<Module::Type>& modulesToCheck) {
    bool requirementsCheck = true;

    for (const auto moduleType : modulesToCheck) {
        const auto& requirements = modulesRequirements.at(moduleType);

        std::vector<const char*> layers{};
        std::vector<const char*> extensions{};

        bool moduleRequirementsCheck = true;

        // Check layers
        {
            const std::vector<const char*> layersNotFound = checkRequirementsLayers(_instanceInfo, requirements.mandatoryInstanceLayers, layers);
            moduleRequirementsCheck = moduleRequirementsCheck && layersNotFound.size() == 0;

            for (const char* const layerName : layersNotFound) {
                LUG_LOG.warn("Can't load mandatory layer '{}' for module '{}'", layerName, moduleType);
            }
        }

        {
            const std::vector<const char*> layersNotFound = checkRequirementsLayers(_instanceInfo, requirements.optionalInstanceLayers, layers);

            for (const char* layerName : layersNotFound) {
                LUG_LOG.warn("Can't load optional layer '{}' for module '{}'", layerName, moduleType);
            }
        }

        // Check extensions
        {
            const std::vector<const char*> extensionsNotFound = checkRequirementsExtensions(_instanceInfo, requirements.mandatoryInstanceExtensions, extensions);
            moduleRequirementsCheck = moduleRequirementsCheck && extensionsNotFound.size() == 0;

            for (const char* const extensionName : extensionsNotFound) {
                LUG_LOG.warn("Can't load mandatory extension '{}' for module '{}'", extensionName, moduleType);
            }
        }

        {
            const std::vector<const char*> extensionsNotFound = checkRequirementsExtensions(_instanceInfo, requirements.optionalInstanceExtensions, extensions);

            for (const char* extensionName : extensionsNotFound) {
                LUG_LOG.warn("Can't load optional extension '{}' for module '{}'", extensionName, moduleType);
            }
        }

        if (moduleRequirementsCheck) {
            _loadedInstanceLayers.insert(_loadedInstanceLayers.end(), layers.begin(), layers.end());
            _loadedInstanceExtensions.insert(_loadedInstanceExtensions.end(), extensions.begin(), extensions.end());
        } else {
            _graphics.unsupportedModule(moduleType);
        }

        requirementsCheck = requirementsCheck && moduleRequirementsCheck;
    }

    return requirementsCheck;
}

bool Renderer::checkRequirementsDevice(const PhysicalDeviceInfo& physicalDeviceInfo, const std::set<Module::Type>& modulesToCheck, bool finalization, bool quiet) {
    bool requirementsCheck = true;

    for (const auto moduleType : modulesToCheck) {
        const auto& requirements = modulesRequirements.at(moduleType);

        std::vector<const char*> extensions{};
        VkPhysicalDeviceFeatures features{};
        std::set<int8_t> queueFamiliesIdx{};

        bool moduleRequirementsCheck = true;

        // Check extensions
        {
            const std::vector<const char*> extensionsNotFound = checkRequirementsExtensions(physicalDeviceInfo, requirements.mandatoryDeviceExtensions, extensions);
            moduleRequirementsCheck = moduleRequirementsCheck && extensionsNotFound.size() == 0;

            if (!quiet) {
                for (const char* const extensionName : extensionsNotFound) {
                    LUG_LOG.warn("Device {}: Can't load mandatory extension '{}' for module '{}'", physicalDeviceInfo.properties.deviceName, extensionName, moduleType);
                }
            }
        }

        {
            const std::vector<const char*> extensionsNotFound = checkRequirementsExtensions(physicalDeviceInfo, requirements.optionalDeviceExtensions, extensions);

            if (!quiet) {
                for (const char* extensionName : extensionsNotFound) {
                    LUG_LOG.warn("Device {}: Can't load optional extension '{}' for module '{}'", physicalDeviceInfo.properties.deviceName, extensionName, moduleType);
                }
            }
        }

        // TODO: Log error
#define LUG_CHECK_VULKAN_PHYSICAL_DEVICE_MANDATORY_FEATURES(featureName)                                                                                              \
    {                                                                                                                                                                 \
        if (requirements.mandatoryFeatures.featureName == VK_TRUE) {                                                                                                  \
            if (physicalDeviceInfo.features.featureName == VK_TRUE) {                                                                                                 \
                features.featureName = VK_TRUE;                                                                                                                       \
            } else {                                                                                                                                                  \
                if (!quiet) {                                                                                                                                         \
                    LUG_LOG.warn("Device {}: Can't load mandatory feature '{}' for module '{}'", physicalDeviceInfo.properties.deviceName, #featureName, moduleType); \
                }                                                                                                                                                     \
                moduleRequirementsCheck = false;                                                                                                                      \
            }                                                                                                                                                         \
        }                                                                                                                                                             \
    }
        LUG_VULKAN_PHYSICAL_DEVICE_FEATURES(LUG_CHECK_VULKAN_PHYSICAL_DEVICE_MANDATORY_FEATURES);
#undef LUG_CHECK_VULKAN_PHYSICAL_DEVICE_MANDATORY_FEATURES

        // TODO: Log error
#define LUG_CHECK_VULKAN_PHYSICAL_DEVICE_OPTIONNAL_FEATURES(featureName)                                                                                         \
    {                                                                                                                                                            \
        if (requirements.optionalFeatures.featureName == VK_TRUE) {                                                                                              \
            if (physicalDeviceInfo.features.featureName == VK_TRUE) {                                                                                            \
                features.featureName = VK_TRUE;                                                                                                                  \
            } else if (!quiet) {                                                                                                                                 \
                LUG_LOG.warn("Device {}: Can't load optional feature '{}' for module '{}'", physicalDeviceInfo.properties.deviceName, #featureName, moduleType); \
            }                                                                                                                                                    \
        }                                                                                                                                                        \
    }
        LUG_VULKAN_PHYSICAL_DEVICE_FEATURES(LUG_CHECK_VULKAN_PHYSICAL_DEVICE_OPTIONNAL_FEATURES);
#undef LUG_CHECK_VULKAN_PHYSICAL_DEVICE_MANDATORY_FEATURES

        if (finalization) {
            if (moduleRequirementsCheck) {
                _loadedDeviceExtensions.insert(_loadedDeviceExtensions.end(), extensions.begin(), extensions.end());

#define LUG_FILL_VULKAN_PHYSICAL_DEVICE_FEATURES(featureName) _loadedDeviceFeatures.featureName = _loadedDeviceFeatures.featureName || features.featureName;
                LUG_VULKAN_PHYSICAL_DEVICE_FEATURES(LUG_FILL_VULKAN_PHYSICAL_DEVICE_FEATURES);
#undef LUG_FILL_VULKAN_PHYSICAL_DEVICE_FEATURES
            } else {
                _graphics.unsupportedModule(moduleType);
            }
        }

        requirementsCheck = requirementsCheck && moduleRequirementsCheck;
    }

    return requirementsCheck;
}

template<typename Info>
inline std::vector<const char*> Renderer::checkRequirementsLayers(const Info& info, const std::vector<const char*>& layers, std::vector<const char*>& layersFound) {
    std::vector<const char*> layersNotFound{};

    for (const char* layerName : layers) {
        if (info.containsLayer(layerName)) {
            layersFound.push_back(layerName);
        } else {
            layersNotFound.push_back(layerName);
        }
    }

    return layersNotFound;
}

template<typename Info>
inline std::vector<const char*> Renderer::checkRequirementsExtensions(const Info& info, const std::vector<const char*>& extensions, std::vector<const char*>& extensionsFound) {
    std::vector<const char*> extensionsNotFound{};

    for (const char* extensionName : extensions) {
        if (info.containsExtension(extensionName)) {
            extensionsFound.push_back(extensionName);
        } else {
            extensionsNotFound.push_back(extensionName);
        }
    }

    return extensionsNotFound;
}

::lug::Graphics::Render::Window* Renderer::createWindow(Render::Window::InitInfo& initInfo) {
    if (!_window) {
        _window = Render::Window::create(*this, initInfo);
    }

    if (_window && !_window->initRender()) {
        _window.reset();
    }

    return _window.get();
}

::lug::Graphics::Render::Window* Renderer::getWindow() {
    return _window.get();
}

FrameStatus Renderer::beginFrame(const lug::System::Time& elapsedTime) {
    const auto status = _window->beginFrame(elapsedTime);
    if (status != FrameStatus::Ready) {
        return status;
    }

    _currentFrameStats = {};
    _currentFrameStats.frameNumber = _renderStats.frame.frameNumber + 1;
    _currentFrameStats.frameTimeMs = elapsedTime.getMilliseconds<float>();
    return FrameStatus::Ready;
}

FrameStatus Renderer::endFrame() {
    if (!_window->render()) {
        return FrameStatus::Error;
    }

    for (auto& renderView: _window->getRenderViews()) {
        if (!renderView->endFrame()) {
            return FrameStatus::Error;
        }
    }

    // Window::endFrame records the GUI and presents the image.
    const auto status = _window->endFrame();
    if (status != FrameStatus::Ready) {
        return status;
    }

    _currentFrameStats.drawCalls = _currentFrameStats.sceneDrawCalls + _currentFrameStats.shadowDrawCalls
        + _currentFrameStats.skyBoxDrawCalls + _currentFrameStats.postProcessDrawCalls + _currentFrameStats.guiDrawCalls;
    _renderStats.frame = _currentFrameStats;
    _renderStats.resources = _descriptorSetAllocator.getStats();
    return FrameStatus::Ready;
}

} // Vulkan
} // Graphics
} // lug
