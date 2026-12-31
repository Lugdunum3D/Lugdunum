#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

#include <lug/Graphics/Builder/Texture.hpp>
#include <lug/Graphics/Graphics.hpp>
#include <lug/Graphics/ResourceManager.hpp>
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

void check(Renderer& renderer, unsigned w, unsigned h, bool srgb, bool generate = true) {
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
    CHECK(image.getUsage() & VK_IMAGE_USAGE_STORAGE_BIT);
    CHECK(image.getFormat() == VK_FORMAT_R8G8B8A8_UNORM);
    CHECK(image.getMipLevels() > 1);
    auto previous = read(renderer.getDevice(), image, 0);
    CHECK(previous.bytes == data);
    for (unsigned level = 1; level < image.getMipLevels(); ++level) {
        auto next = read(renderer.getDevice(), image, level);
        CHECK(previous.width > 1 || previous.height > 1);
        CHECK(next.width == std::max(1u, previous.width / 2) && next.height == std::max(1u, previous.height / 2));
        checkReduction(previous, next, srgb);
        previous = std::move(next);
    }
    CHECK(previous.width == 1 && previous.height == 1);
    std::cout << "PASS compute" << (srgb ? " sRGB " : " UNORM ") << w << "x" << h
              << ", levels=" << image.getMipLevels() << ", red=" << int(previous.bytes[0])
              << ", alpha=" << int(previous.bytes[3]) << '\n';
}

void checkRejected(Renderer& renderer, const char* name, uint32_t width, uint32_t height, Format format) {
    const auto memory = API::DeviceMemory::getStats();
    const auto resources = renderer.getResourceManager()->getStats().total;
    const auto sets = renderer.getDescriptorSetAllocator().getStats().descriptorSets;
    const std::vector<uint8_t> pixels(size_t(width) * height * 4);
    lug::Graphics::Builder::Texture builder(renderer);
    builder.setName(name);
    builder.setGenerateMipmaps(true);
    CHECK(builder.addLayer(width, height, format, pixels.data()));
    CHECK(!builder.build());
    CHECK(renderer.getResourceManager()->getStats().total == resources);
    CHECK(renderer.getDescriptorSetAllocator().getStats().descriptorSets == sets);
    CHECK(API::DeviceMemory::getStats().live == memory.live && API::DeviceMemory::getStats().bytes == memory.bytes);
}

void checkMissingShader(Renderer& renderer, const std::string& source) {
    // None of these cases should need a pipeline, even with no shader installed.
    check(renderer, 1, 1, true);
    check(renderer, 16, 8, false, false);
    {
        lug::Graphics::Builder::Texture target(renderer);
        target.setGenerateMipmaps(true);
        target.setMipLevels(3);
        CHECK(target.addLayer(8, 4, Format::R8G8B8A8_UNORM));
        const auto texture = target.build();
        CHECK(texture);
        const auto& image = static_cast<const Render::Texture&>(*texture.get()).getImage();
        CHECK(image.getMipLevels() == 3 && !(image.getUsage() & VK_IMAGE_USAGE_STORAGE_BIT));
    }

    for (auto format : {Format::R8G8B8A8_SRGB, Format::R8G8B8A8_UNORM}) {
        checkRejected(renderer, "missing-shader", 2, 2, format);
    }

    // Restore a private copy in the test working directory and retry on the same device.
    const auto path = renderer.getInfo().shadersRoot + "mipmap.comp.spv";
    {
        std::ifstream input(source + "mipmap.comp.spv", std::ios::binary);
        CHECK(input.good() && !std::ifstream(path, std::ios::binary));
        struct RemoveCopy {
            const std::string& filename;
            ~RemoveCopy() { std::remove(filename.c_str()); }
        } cleanup{path};
        std::ofstream output(path, std::ios::binary);
        output << input.rdbuf();
        output.close();
        CHECK(output.good());
        CHECK(renderer.getMipmapPipeline());
    }
    CHECK(!std::ifstream(path, std::ios::binary));
    check(renderer, 7, 5, true);
    std::cout << "PASS single level, explicit levels, missing shader, retry and pipeline reuse\n";
}

void run(const char* root, bool shader) {
    lug::Graphics::Graphics graphics{"Mipmaps", {1, 0, 0}};
    lug::Graphics::Graphics::InitInfo info{};
    info.rendererType = lug::Graphics::Renderer::Type::Vulkan;
    // An interrupted run must not supply the shader for the next negative test.
    info.rendererInitInfo.shadersRoot = shader ? root :
        "mipmap-retry-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-";
    info.mandatoryModules = {lug::Graphics::Module::Type::Core};
    CHECK(graphics.init(info));
    auto& renderer = static_cast<Renderer&>(*graphics.getRenderer());
    if (!shader) {
        checkMissingShader(renderer, root);
        return;
    }
    for (bool srgb : {false, true}) {
        check(renderer, 2, 2, srgb);
        check(renderer, 7, 5, srgb);
        check(renderer, 19, 17, srgb);
        check(renderer, 1, 17, srgb);
        check(renderer, 31, 1, srgb);
    }
    // Use a valid cached pipeline so only the oversized image can cause this rejection.
    const auto limit = renderer.getPhysicalDeviceInfo()->properties.limits.maxImageDimension2D;
    checkRejected(renderer, "oversized", limit + 1, 1, Format::R8G8B8A8_UNORM);
    std::cout << "PASS oversized mipmap image rejected without allocations\n";
    CHECK(graphics.finishInit());
    check(renderer, 19, 7, true);
}
} // namespace

int main(int argc, char** argv) {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        CHECK(argc == 2);
        run(argv[1], true);
        run(argv[1], false);
        const auto stats = API::DeviceMemory::getStats();
        CHECK(stats.live == 0 && stats.bytes == 0);
    } catch (const std::exception& error) {
        std::cerr << "Mipmaps failed at " << error.what() << '\n';
        return 1;
    }
    return 0;
}
