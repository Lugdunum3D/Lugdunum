#include <iostream>
#include <stdexcept>
#include <lug/Graphics/Graphics.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

int main() {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        lug::Graphics::Graphics graphics{"Device selection", {1, 0, 0}};
        lug::Graphics::Graphics::InitInfo info{};
        info.rendererType = lug::Graphics::Renderer::Type::Vulkan;
        info.mandatoryModules = {lug::Graphics::Module::Type::Core};
        CHECK(graphics.init(info));
        auto& renderer = static_cast<lug::Graphics::Vulkan::Renderer&>(*graphics.getRenderer());
        auto& devices = renderer.getPhysicalDeviceInfos();
        // Base each rejection on a device that actually passed all other requirements.
        CHECK(renderer.getPhysicalDeviceInfo());
        auto split = *renderer.getPhysicalDeviceInfo();
        split.properties.deviceType = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
        split.properties.apiVersion = VK_API_VERSION_1_4;
        auto legacy = split;
        legacy.properties.apiVersion = VK_MAKE_API_VERSION(0, 1, 3, 999);
        split.queueFamilies = {{VK_QUEUE_GRAPHICS_BIT, 1}, {VK_QUEUE_COMPUTE_BIT, 1}};

        for (auto* candidate : {&legacy, &split}) {
            renderer.getPreferences().device = candidate;
            CHECK(!graphics.finishInit());
            CHECK(!renderer.getPhysicalDeviceInfo());
        }

        // No live VkDevice refers to the inventory after the failed requests.
        renderer.getPreferences().device = nullptr;
        devices.insert(devices.begin(), {legacy, split});
        CHECK(graphics.finishInit());
        auto* selected = renderer.getPhysicalDeviceInfo();
        CHECK(selected && selected != &devices[0] && selected != &devices[1]);
        CHECK(selected->properties.apiVersion >= VK_API_VERSION_1_4);
        CHECK(!renderer.isDeviceExtensionLoaded(VK_KHR_MAINTENANCE2_EXTENSION_NAME));
        const auto* queue = renderer.getDevice().getQueue("queue_graphics");
        constexpr auto required = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
        CHECK(queue && (queue->getQueueFamily()->getFlags() & required) == required);

        renderer.getPreferences().device = selected;
        CHECK(graphics.finishInit());
        CHECK(renderer.getPhysicalDeviceInfo() == selected);
        std::cout << "PASS Vulkan 1.4, shared graphics/compute family, explicit and automatic selection, recreation\n";
    } catch (const std::exception& error) {
        std::cerr << "Device selection failed at " << error.what() << '\n';
        return 1;
    }
    return 0;
}
