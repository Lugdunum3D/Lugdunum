#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

#include <lug/Graphics/Builder/Texture.hpp>
#include <lug/Graphics/Graphics.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Fence.hpp>
#include <lug/Graphics/Vulkan/Render/ImageReadback.hpp>
#include <lug/Graphics/Vulkan/Render/Texture.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>

namespace {
using namespace lug::Graphics::Vulkan;
using Readback = Render::ImageReadback;
using Format = Render::Texture::Format;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)

Readback::Pixels read(const API::Device& device, const API::Image& image, uint32_t level) {
    const auto* queue = device.getQueue("queue_graphics");
    API::CommandPool pool;
    CHECK(API::Builder::CommandPool(device, *queue->getQueueFamily()).build(pool));
    API::CommandBuffer commands;
    API::Fence fence;
    CHECK(API::Builder::CommandBuffer(device, pool).build(commands));
    CHECK(API::Builder::Fence(device).build(fence));
    Readback capture(device);
    constexpr Readback::Access sample{VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT};
    constexpr auto layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    CHECK(commands.begin());
    CHECK(!capture.record(commands, image, layout, sample, sample, image.getMipLevels()));
    CHECK(capture.record(commands, image, layout, sample, sample, level));
    CHECK(commands.end());
    CHECK(queue->submit(commands, {}, {}, {}, static_cast<VkFence>(fence)));
    capture.submitted(fence);
    CHECK(fence.wait());
    Readback::Pixels pixels;
    CHECK(capture.tryRead(pixels) == VK_SUCCESS);
    return pixels;
}

// Independent reference: integrate the overlapping area of two grids on [0, 1].
double overlap(unsigned a, unsigned n, unsigned b, unsigned m) {
    return std::max(0., std::min(double(a + 1) / n, double(b + 1) / m) - std::max(double(a) / n, double(b) / m));
}

void checkReduction(const Readback::Pixels& src, const Readback::Pixels& dst, bool srgb) {
    for (unsigned y = 0; y < dst.height; ++y) for (unsigned x = 0; x < dst.width; ++x) {
        for (unsigned c = 0; c < 4; ++c) {
            double value = 0;
            for (unsigned j = 0; j < src.height; ++j) for (unsigned i = 0; i < src.width; ++i) {
                double v = src.bytes[4 * (i + j * src.width) + c] / 255.;
                if (srgb && c != 3) v = v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
                value += v * overlap(x, dst.width, i, src.width) * overlap(y, dst.height, j, src.height);
            }
            value *= dst.width * dst.height;
            if (srgb && c != 3) value = value <= .0031308 ? value * 12.92 : 1.055 * std::pow(value, 1 / 2.4) - .055;
            CHECK(std::abs(dst.bytes[4 * (x + y * dst.width) + c] - std::round(value * 255)) <= 1);
        }
    }
}

void check(Renderer& renderer, unsigned w, unsigned h, bool srgb, bool generate = true, bool shader = true) {
    std::vector<uint8_t> data(w * h * 4);
    for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
        auto* p = &data[4 * (y * w + x)];
        p[0] = p[3] = (x + y) % 2 ? 255 : 0;
        p[1] = x == w - 1 ? 255 : 0;
        p[2] = y == h - 1 ? 255 : uint8_t((x * 13 + y * 9) % 256);
    }
    lug::Graphics::Builder::Texture builder(renderer);
    builder.setGenerateMipmaps(generate);
    const auto format = srgb ? Format::R8G8B8A8_SRGB : Format::R8G8B8A8_UNORM;
    CHECK(builder.addLayer(w, h, format, data.data()));
    const auto sets = renderer.getDescriptorSetAllocator().getStats().descriptorSets;
    const auto texture = builder.build();
    CHECK(renderer.getDescriptorSetAllocator().getStats().descriptorSets == sets);
    CHECK(texture && texture->getFormat() == format);
    const auto& image = static_cast<const Render::Texture&>(*texture.get()).getImage();
    if (!generate || (w == 1 && h == 1)) {
        CHECK(image.getMipLevels() == 1 && !(image.getUsage() & VK_IMAGE_USAGE_STORAGE_BIT));
        return;
    }
    const bool compute = (image.getUsage() & VK_IMAGE_USAGE_STORAGE_BIT) != 0;
    const auto gpu = renderer.getPhysicalDeviceInfo()->handle;
    const auto queue = renderer.getDevice().getQueue("queue_graphics");
    VkImageFormatProperties props{};
    const auto usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    const bool storage = vkGetPhysicalDeviceImageFormatProperties(gpu, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_TYPE_2D,
        VK_IMAGE_TILING_OPTIMAL, usage | VK_IMAGE_USAGE_STORAGE_BIT, srgb ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0,
        &props) == VK_SUCCESS;
    const bool canCompute = storage && (queue->getQueueFamily()->getFlags() & VK_QUEUE_COMPUTE_BIT) &&
                            (!srgb || renderer.isDeviceExtensionLoaded(VK_KHR_MAINTENANCE2_EXTENSION_NAME));
    CHECK(compute == (shader && renderer.getPreferences().useComputeMipmaps && canCompute));
    if (image.getMipLevels() == 1) {
        VkFormatProperties features{};
        vkGetPhysicalDeviceFormatProperties(gpu, image.getFormat(), &features);
        constexpr auto blit = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
                              VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        CHECK(!compute && ((features.optimalTilingFeatures & blit) != blit ||
              vkGetPhysicalDeviceImageFormatProperties(gpu, image.getFormat(), VK_IMAGE_TYPE_2D,
                  VK_IMAGE_TILING_OPTIMAL, usage, 0, &props) != VK_SUCCESS));
        std::cout << "PASS level zero fallback\n";
        return;
    }
    auto previous = read(renderer.getDevice(), image, 0);
    CHECK(previous.bytes == data);
    for (unsigned level = 1; level < image.getMipLevels(); ++level) {
        auto next = read(renderer.getDevice(), image, level);
        // A linear blit samples the center of the footprint. It is not an area filter for odd dimensions.
        CHECK(next.width == std::max(1u, previous.width / 2) && next.height == std::max(1u, previous.height / 2));
        if (compute || ((previous.width == 1 || previous.width % 2 == 0) &&
                        (previous.height == 1 || previous.height % 2 == 0))) {
            checkReduction(previous, next, srgb);
        }
        previous = std::move(next);
    }
    CHECK(previous.width == 1 && previous.height == 1);
    std::cout << "PASS " << (compute ? "compute" : "blit") << (srgb ? " sRGB " : " UNORM ") << w << "x" << h
              << ", levels=" << image.getMipLevels() << ", red=" << int(previous.bytes[0])
              << ", alpha=" << int(previous.bytes[3]) << '\n';
}

void run(const char* root, bool shader) {
    lug::Graphics::Graphics graphics{"Mipmaps", {1, 0, 0}};
    lug::Graphics::Graphics::InitInfo info{};
    info.rendererType = lug::Graphics::Renderer::Type::Vulkan;
    info.rendererInitInfo.shadersRoot = root;
    info.mandatoryModules = {lug::Graphics::Module::Type::Core};
    CHECK(graphics.init(info));
    auto& renderer = static_cast<Renderer&>(*graphics.getRenderer());
    if (!shader) {
        check(renderer, 2, 2, true, true, false);
        check(renderer, 4, 4, false, true, false);
        return;
    }
    check(renderer, 1, 1, true);
    check(renderer, 16, 8, false, false);
    for (bool srgb : {false, true}) {
        check(renderer, 2, 2, srgb);
        check(renderer, 7, 5, srgb);
        check(renderer, 19, 17, srgb);
        check(renderer, 1, 17, srgb);
        check(renderer, 31, 1, srgb);
    }
    renderer.getPreferences().useComputeMipmaps = false;
    check(renderer, 2, 2, true);
    check(renderer, 16, 8, false);
    renderer.getPreferences().useComputeMipmaps = true;
    CHECK(graphics.finishInit());
    check(renderer, 19, 7, true);
}
} // namespace

int main(int argc, char** argv) {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        CHECK(argc == 2);
        run(argv[1], true);
        run("missing-mipmap-shaders/", false);
        const auto stats = API::DeviceMemory::getStats();
        CHECK(stats.live == 0 && stats.bytes == 0);
    } catch (const std::exception& error) {
        std::cerr << "Mipmaps failed at " << error.what() << '\n';
        return 1;
    }
    return 0;
}
