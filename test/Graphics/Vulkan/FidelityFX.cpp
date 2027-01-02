#include <algorithm>
#include <cmath>
#include <lug/Graphics/Vulkan/Render/TemporalJitter.hpp>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <lug/Graphics/Graphics.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>
#include "FidelityFX.hpp"

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

namespace {
using namespace lug::Graphics::Vulkan;

void diagnostic(uint32_t type, const wchar_t* message) {
    std::fprintf(stderr, "FSR diagnostic %u: %ls\n", type, message);
}

void checkContext(const Renderer& renderer) {
    CHECK(renderer.isFsrSupported());
    CHECK(renderer.isDeviceExtensionLoaded(VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME));
    const auto& provider = *FidelityFX::get(renderer);
    auto backend = provider.backend;
    CHECK(backend.vkPhysicalDevice == renderer.getPhysicalDeviceInfo()->handle);
    CHECK(backend.vkDevice == static_cast<VkDevice>(renderer.getDevice()));
    CHECK(backend.vkDeviceProcAddr == vkGetDeviceProcAddr);

    const auto& api = provider.api;
    int32_t phases{};
    ffxQueryDescUpscaleGetJitterPhaseCount jitter{{FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTERPHASECOUNT}, 1280, 1920, &phases};
    CHECK(api.Query(nullptr, &jitter.header) == FFX_API_RETURN_OK && phases == 18);

    Render::TemporalJitter sample;
    for (int32_t i = 0; i < phases; ++i) {
        float x{}, y{};
        ffxQueryDescUpscaleGetJitterOffset offset{{FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTEROFFSET}, i, phases, &x, &y};
        CHECK(api.Query(nullptr, &offset.header) == FFX_API_RETURN_OK);
        sample.advance(i != 0, 1280, 1920);
        CHECK(std::abs(x - sample.x) < 1.e-6f && std::abs(y - sample.y) < 1.e-6f);
    }
    ffxCreateContextDescUpscale desc{{FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &backend.header}};
    desc.maxRenderSize = {1280, 720};
    desc.maxUpscaleSize = {1920, 1080};
    desc.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE | FFX_UPSCALE_ENABLE_DEBUG_CHECKING;
    desc.fpMessage = diagnostic;
    ffxContext context{};
    CHECK(api.CreateContext(&context, &desc.header, nullptr) == FFX_API_RETURN_OK && context);
    ffxQueryGetProviderVersion version{{FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION}};
    const bool correct = api.Query(&context, &version.header) == FFX_API_RETURN_OK &&
                         version.versionName && std::strcmp(version.versionName, "3.1.4") == 0;
    CHECK(api.DestroyContext(&context, nullptr) == FFX_API_RETURN_OK);
    CHECK(correct);
    std::printf("FSR provider: 3.1.4 on %s, %d jitter phases\n", renderer.getPhysicalDeviceInfo()->properties.deviceName, phases);
}
} // namespace

int main() {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        PhysicalDeviceInfo reduced{};
        lug::Graphics::Graphics graphics{"FidelityFX", {1, 0, 0}};
        lug::Graphics::Graphics::InitInfo info{};
        info.rendererType = lug::Graphics::Renderer::Type::Vulkan;
        info.mandatoryModules = {lug::Graphics::Module::Type::Core};
        CHECK(graphics.init(info));
        auto& renderer = static_cast<Renderer&>(*graphics.getRenderer());
        auto* selected = renderer.getPhysicalDeviceInfo();
        checkContext(renderer);
        CHECK(graphics.finishInit());
        checkContext(renderer);

        // Hide only optional capabilities on the selected physical device.
        renderer.getPreferences().device = &reduced;
        for (bool hideExtension : {false, true}) {
            reduced = *selected;
            if (hideExtension) {
                auto& extensions = reduced.extensions;
                extensions.erase(std::remove_if(extensions.begin(), extensions.end(), [](const VkExtensionProperties& ext) {
                    return std::strcmp(ext.extensionName, VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME) == 0;
                }), extensions.end());
            } else {
                reduced.features.shaderInt16 = VK_FALSE;
            }
            CHECK(graphics.finishInit());
            CHECK(renderer.getPhysicalDeviceInfo() == &reduced);
            CHECK(!renderer.isFsrSupported());
            CHECK(!renderer.isDeviceExtensionLoaded(VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME));
        }
        renderer.getPreferences().device = selected;
        CHECK(graphics.finishInit());
        checkContext(renderer);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Failed: %s\n", error.what());
        return 1;
    }
}
