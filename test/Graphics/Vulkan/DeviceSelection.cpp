#include <iostream>
#include <stdexcept>
#include <lug/Graphics/Graphics.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

namespace {
using namespace lug::Graphics::Vulkan;
constexpr auto required = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;

void checkParents(const API::Device& device) {
    for (const auto& family : device.getQueueFamilies()) {
        for (const auto& queue : family.getQueues()) {
            CHECK(queue.getQueueFamily() == &family);
        }
    }
}
} // namespace

int main() {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        lug::Graphics::Vulkan::PhysicalDeviceInfo reduced{};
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
        auto variant = split;
        variant.properties.apiVersion = VK_MAKE_API_VERSION(1, 1, 4, 0);
        split.queueFamilies = {{VK_QUEUE_GRAPHICS_BIT, 1}, {VK_QUEUE_COMPUTE_BIT, 1}};

        for (auto* candidate : {&legacy, &variant, &split}) {
            renderer.getPreferences().device = candidate;
            CHECK(!graphics.finishInit());
            CHECK(!renderer.getPhysicalDeviceInfo());
        }

        // No live VkDevice refers to the inventory after the failed requests.
        renderer.getPreferences().device = nullptr;
        devices.insert(devices.begin(), {legacy, variant, split});
        CHECK(graphics.finishInit());
        auto* selected = renderer.getPhysicalDeviceInfo();
        CHECK(selected && selected != &devices[0] && selected != &devices[1] && selected != &devices[2]);
        CHECK(selected->properties.apiVersion >= VK_API_VERSION_1_4);
        CHECK(!renderer.isDeviceExtensionLoaded(VK_KHR_MAINTENANCE2_EXTENSION_NAME));
        const auto& device = renderer.getDevice();
        checkParents(device);
        const auto* queue = device.getQueue("queue_graphics");
        CHECK(queue && (queue->getQueueFamily()->getFlags() & required) == required);

        renderer.getPreferences().device = selected;
        CHECK(graphics.finishInit());
        CHECK(renderer.getPhysicalDeviceInfo() == selected);
        std::cout << "PASS Vulkan 1.4, variant rejection, explicit and automatic selection, recreation\n";

        // Keep the driver's family indices intact. Only hide queues or reduce their counts.
        reduced = *selected;
        renderer.getPreferences().device = &reduced;
        checkParents(device);
        const auto* recreated = device.getQueue("queue_graphics");
        CHECK(recreated);
        const auto graphicsIndex = recreated->getQueueFamily()->getIdx();
        for (auto& family : reduced.queueFamilies) family.queueCount = 0;
        auto& graphicsFamily = reduced.queueFamilies[graphicsIndex];
        graphicsFamily.queueCount = 1;
        for (auto& family : reduced.queueFamilies) {
            if (&family == &graphicsFamily || !(family.queueFlags & (required | VK_QUEUE_TRANSFER_BIT))) continue;
            family.queueCount = 1;
            CHECK(graphics.finishInit());
            CHECK(device.getQueueFamilies().size() == 2);
            checkParents(device);
            std::cout << "PASS two queue families retain their owners\n";
            family.queueCount = 0;
            break;
        }

        // A single graphics + compute queue can transfer even without an explicit transfer bit.
        graphicsFamily.queueFlags &= ~VK_QUEUE_TRANSFER_BIT;
        CHECK(graphics.finishInit());
        CHECK(device.getQueueFamilies().size() == 1);
        checkParents(device);
        const auto* shared = device.getQueue("queue_graphics");
        CHECK(shared && shared == device.getQueue("queue_transfer"));
        CHECK(shared->getQueueFamily()->getFlags() == graphicsFamily.queueFlags);
        std::cout << "PASS shared queue with implicit transfer support\n";
    } catch (const std::exception& error) {
        std::cerr << "Device selection failed at " << error.what() << '\n';
        return 1;
    }
    return 0;
}
