#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

#include <lug/Graphics/Graphics.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Buffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Framebuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Image.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Builder/RenderPass.hpp>
#include <lug/Graphics/Vulkan/Render/ImageReadback.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>

namespace {

namespace API = lug::Graphics::Vulkan::API;
using lug::Graphics::Vulkan::Render::ImageReadback;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

constexpr ImageReadback::Access write{VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT};
constexpr ImageReadback::Access sample{VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT};
constexpr auto destination = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
constexpr auto sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

struct Target {
    API::DeviceMemory memory;
    API::Image image;

    Target(const API::Device& device, VkFormat format, uint32_t width, uint32_t height,
           VkImageUsageFlags usage, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT) {
        API::Builder::Image builder{device};
        builder.setPreferedFormats({format});
        builder.setExtent({width, height, 1});
        builder.setUsage(usage);
        builder.setSampleCount(samples);
        CHECK(builder.build(image));
        API::Builder::DeviceMemory allocation{device};
        allocation.setMemoryFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        CHECK(allocation.addImage(image) && allocation.build(memory));
    }
};

std::vector<uint8_t> pattern(VkFormat format, uint32_t width, uint32_t height) {
    std::vector<uint8_t> data;
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            if (format == VK_FORMAT_R16G16B16A16_SFLOAT) {
                // 8, -0.5, a positive subnormal, and 1. Vary both coordinates.
                const uint16_t bits[]{static_cast<uint16_t>(0x4800 + x), 0xb800, static_cast<uint16_t>(1 + y), 0x3c00};
                const auto* bytes = reinterpret_cast<const uint8_t*>(bits);
                data.insert(data.end(), bytes, bytes + sizeof(bits));
            } else {
                const auto red = static_cast<uint8_t>(x + 3);
                const auto blue = static_cast<uint8_t>(200 - y);
                const bool bgra = format == VK_FORMAT_B8G8R8A8_UNORM;
                data.insert(data.end(), {bgra ? blue : red, 81, bgra ? red : blue, 127});
            }
        }
    }
    return data;
}

void checkPixels(const ImageReadback::Pixels& pixels, VkFormat format, uint32_t width, uint32_t height,
                 const std::vector<uint8_t>& expected) {
    CHECK(pixels.format == format && pixels.width == width && pixels.height == height);
    CHECK(pixels.bytes == expected);
    std::array<float, 4> color{};
    CHECK(!pixels.rgba(width, 0, color) && !pixels.rgba(0, height, color));
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            CHECK(pixels.rgba(x, y, color));
            if (format == VK_FORMAT_R16G16B16A16_SFLOAT) {
                CHECK(color[0] == 8.f + x / 128.f && color[1] == -0.5f);
                CHECK(color[2] == std::ldexp(1.f + y, -24) && color[3] == 1.f);
            } else {
                CHECK(color[0] == (x + 3) / 255.f && color[1] == 81 / 255.f);
                CHECK(color[2] == (200 - y) / 255.f && color[3] == 127 / 255.f);
            }
        }
    }
}

void roundTrip(const API::Device& device, const API::Queue& queue, const API::CommandPool& pool,
               API::Fence& fence, ImageReadback& first, ImageReadback& second, VkFormat format, uint32_t width, uint32_t height) {
    const auto data = pattern(format, width, height);
    CHECK(data.size() <= 65536 && data.size() % 4 == 0);
    Target target{device, format, width, height,
                  VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT};

    API::DeviceMemory memory;
    API::Buffer upload;
    API::Builder::Buffer buffer{device};
    buffer.setSize(data.size());
    buffer.setUsage(VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    CHECK(buffer.build(upload));
    API::Builder::DeviceMemory allocation{device};
    allocation.setMemoryFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    CHECK(allocation.addBuffer(upload) && allocation.build(memory));

    API::CommandBuffer commands;
    API::Builder::CommandBuffer recorder{device, pool};
    CHECK(recorder.build(commands));
    CHECK(commands.begin());
    commands.updateBuffer(upload, data.data(), data.size());
    API::CommandBuffer::CmdPipelineBarrier barrier;
    barrier.bufferMemoryBarriers.resize(1);
    auto& ready = barrier.bufferMemoryBarriers.front();
    ready.buffer = &upload;
    ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    ready.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.imageMemoryBarriers.resize(1);
    auto& transition = barrier.imageMemoryBarriers.front();
    transition.image = &target.image;
    transition.srcAccessMask = 0;
    transition.dstAccessMask = write.access;
    transition.newLayout = destination;
    commands.pipelineBarrier(barrier, 0, write.stages, write.stages);

    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {width, height, 1};
    const auto cmd = static_cast<VkCommandBuffer>(commands);
    const auto image = static_cast<VkImage>(target.image);
    vkCmdCopyBufferToImage(cmd, static_cast<VkBuffer>(upload), image, destination, 1, &copy);
    CHECK(first.record(commands, target.image, destination, write, write));
    CHECK(!first.record(commands, target.image, destination, write, write));
    ImageReadback::Pixels pixels;
    CHECK(first.tryRead(pixels) == VK_NOT_READY && pixels.bytes.empty());

    // The first capture must restore TRANSFER_DST before this overwrite.
    const VkClearColorValue clear{{0.f, 1.f, 0.f, 1.f}};
    const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(cmd, image, destination, &clear, 1, &range);
    barrier.bufferMemoryBarriers.clear();
    transition.oldLayout = destination;
    transition.newLayout = sampled;
    transition.srcAccessMask = write.access;
    transition.dstAccessMask = sample.access;
    commands.pipelineBarrier(barrier, 0, write.stages, sample.stages);
    CHECK(second.record(commands, target.image, sampled, sample, sample));

    // Reuse the restored shader layout before submission completes.
    transition.oldLayout = sampled;
    transition.newLayout = destination;
    transition.srcAccessMask = sample.access;
    transition.dstAccessMask = write.access;
    commands.pipelineBarrier(barrier, 0, sample.stages, write.stages);
    const VkClearColorValue overwrite{{1.f, 0.f, 0.f, 1.f}};
    vkCmdClearColorImage(cmd, image, destination, &overwrite, 1, &range);
    CHECK(commands.end());
    CHECK(queue.submit(commands, {}, {}, {}, static_cast<VkFence>(fence)));
    first.submitted(fence);
    second.submitted(fence);
    CHECK(fence.wait());
    ImageReadback::Pixels green;
    CHECK(first.tryRead(pixels) == VK_SUCCESS && second.tryRead(green) == VK_SUCCESS);
    CHECK(fence.reset());
    CHECK(first.tryRead(pixels) == VK_NOT_READY);
    checkPixels(pixels, format, width, height, data);
    std::array<float, 4> color{};
    const std::array<float, 4> expected{{0.f, 1.f, 0.f, 1.f}};
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            CHECK(green.rgba(x, y, color) && color == expected);
        }
    }
    const auto name = format == VK_FORMAT_R16G16B16A16_SFLOAT ? "RGBA16F" :
                      format == VK_FORMAT_R8G8B8A8_UNORM ? "RGBA8" : "BGRA8";
    std::cout << "PASS " << width << 'x' << height << ' ' << name << " (" << data.size() << " bytes x 2)\n";
}

// Cover the actual producer stage of a resolved scene attachment. Clearing in
// a render pass requires no shader and keeps the expected values exact.
void checkAttachment(const API::Device& device, const API::Queue& queue, const API::CommandPool& pool) {
    constexpr uint32_t width = 1280;
    constexpr uint32_t height = 720;
    constexpr auto format = VK_FORMAT_R16G16B16A16_SFLOAT;
    constexpr auto layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    constexpr ImageReadback::Access colorWrite{VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
    Target target{device, format, width, height, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};

    API::ImageView view;
    API::Builder::ImageView viewBuilder{device, target.image};
    viewBuilder.setFormat(format);
    CHECK(viewBuilder.build(view));

    API::RenderPass pass;
    API::Builder::RenderPass passBuilder{device};
    const auto attachment = passBuilder.addAttachment({
        0, format, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
        VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED, layout
    });
    API::Builder::RenderPass::SubpassDescription subpass{};
    subpass.colorAttachments.push_back({attachment, layout});
    passBuilder.addSubpass(subpass);
    CHECK(passBuilder.build(pass));

    API::Framebuffer framebuffer;
    API::Builder::Framebuffer frameBuilder{device};
    frameBuilder.setRenderPass(&pass);
    frameBuilder.addAttachment(&view);
    frameBuilder.setWidth(width);
    frameBuilder.setHeight(height);
    CHECK(frameBuilder.build(framebuffer));

    API::CommandBuffer commands;
    API::Builder::CommandBuffer recorder{device, pool};
    CHECK(recorder.build(commands));
    API::Fence fence;
    API::Builder::Fence fenceBuilder{device};
    CHECK(fenceBuilder.build(fence));
    ImageReadback::Pixels pixels;
    {
        ImageReadback capture{device};
        VkClearValue clear{};
        clear.color = {{8.f, 4.f, 0.125f, 1.f}};
        const auto submit = [&]() {
            CHECK(commands.begin());
            commands.beginRenderPass(pass, {framebuffer, {{0, 0}, {width, height}}, {clear}});
            commands.endRenderPass();
            CHECK(capture.record(commands, target.image, layout, colorWrite, colorWrite));
            CHECK(commands.end());
            CHECK(queue.submit(commands, {}, {}, {}, static_cast<VkFence>(fence)));
            capture.submitted(fence);
        };
        submit();
        const auto status = capture.tryRead(pixels);
        if (status == VK_NOT_READY) {
            CHECK(pixels.bytes.empty());
            CHECK(fence.wait() && capture.tryRead(pixels) == VK_SUCCESS);
        } else {
            CHECK(status == VK_SUCCESS);
        }
        CHECK(fence.reset() && commands.reset());
        submit();
    }
    CHECK(fence.getStatus() == VK_SUCCESS);
    const uint16_t expected[]{0x4800, 0x4400, 0x3000, 0x3c00};
    CHECK(pixels.bytes.size() == width * height * sizeof(expected));
    for (size_t i = 0; i < pixels.bytes.size(); i += sizeof(expected)) {
        CHECK(std::memcmp(pixels.bytes.data() + i, expected, sizeof(expected)) == 0);
    }
    std::cout << "PASS 1280x720 HDR color attachment and pending teardown\n";
}

void checkGuards(const API::Device& device, const API::CommandPool& pool) {
    using Memory = API::Builder::DeviceMemory;
    CHECK(Memory::findMemoryType(device, 0, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) == UINT32_MAX);
    const auto& properties = device.getPhysicalDeviceInfo()->memoryProperties;
    const auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    bool nonCoherent = false;
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        const auto available = properties.memoryTypes[i].propertyFlags;
        const bool match = (available & flags) == flags;
        if ((available & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) && !(available & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
            nonCoherent = true;
        }
        CHECK(Memory::findMemoryType(device, 1u << i, flags) == (match ? i : UINT32_MAX));
    }

    std::cout << "Non-coherent host-visible type available: " << (nonCoherent ? "yes" : "no") << '\n';
    API::CommandBuffer commands;
    API::Builder::CommandBuffer recorder{device, pool};
    CHECK(recorder.build(commands) && commands.begin());
    ImageReadback probe{device};
    const auto usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    Target missing{device, VK_FORMAT_R8G8B8A8_UNORM, 1, 1, VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    Target unsupported{device, VK_FORMAT_R8_UNORM, 1, 1, usage};
    Target msaa{device, VK_FORMAT_R8G8B8A8_UNORM, 4, 4, usage | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_SAMPLE_COUNT_4_BIT};
    Target valid{device, VK_FORMAT_R8G8B8A8_UNORM, 1, 1, usage};
    CHECK(!probe.record(commands, missing.image, destination, write, write));
    CHECK(!probe.record(commands, unsupported.image, destination, write, write));
    CHECK(!probe.record(commands, msaa.image, destination, write, write));
    CHECK(!probe.record(commands, valid.image, VK_IMAGE_LAYOUT_UNDEFINED, write, write));
    CHECK(probe.record(commands, valid.image, destination, write, write));
    CHECK(commands.end() && commands.reset());
    probe.discard();
    ImageReadback::Pixels pixels;
    CHECK(probe.tryRead(pixels) == VK_NOT_READY);
    std::cout << "PASS memory types, invalid sources and cancellation\n";
}

} // namespace

int main() {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        lug::Graphics::Graphics graphics{"ImageReadback", {1, 0, 0}};
        lug::Graphics::Graphics::InitInfo info{};
        info.rendererType = lug::Graphics::Renderer::Type::Vulkan;
        info.mandatoryModules = {lug::Graphics::Module::Type::Core};
        CHECK(graphics.init(info));
        const auto& device = static_cast<lug::Graphics::Vulkan::Renderer*>(graphics.getRenderer())->getDevice();
        std::cout << "GPU " << device.getPhysicalDeviceInfo()->properties.deviceName << '\n';
        const auto* queue = device.getQueue("queue_graphics");
        const auto* family = device.getQueueFamily(VK_QUEUE_GRAPHICS_BIT);
        CHECK(queue && family);
        API::CommandPool pool;
        API::Builder::CommandPool poolBuilder{device, *family};
        CHECK(poolBuilder.build(pool));
        checkGuards(device, pool);
        checkAttachment(device, *queue, pool);

        API::Fence fence;
        API::Builder::Fence fenceBuilder{device};
        CHECK(fenceBuilder.build(fence));
        ImageReadback first{device};
        ImageReadback second{device};
        roundTrip(device, *queue, pool, fence, first, second, VK_FORMAT_R8G8B8A8_UNORM, 7, 5);
        roundTrip(device, *queue, pool, fence, first, second, VK_FORMAT_B8G8R8A8_UNORM, 7, 5);
        roundTrip(device, *queue, pool, fence, first, second, VK_FORMAT_R16G16B16A16_SFLOAT, 127, 63);
        roundTrip(device, *queue, pool, fence, first, second, VK_FORMAT_R8G8B8A8_UNORM, 1, 1);
    } catch (const std::exception& error) {
        std::cerr << "ImageReadback failed at " << error.what() << '\n';
        return 1;
    }
    return 0;
}
