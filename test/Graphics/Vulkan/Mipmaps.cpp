#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

#include <lug/Graphics/Builder/Texture.hpp>
#include <lug/Graphics/GltfLoader.hpp>
#include <lug/Graphics/Graphics.hpp>
#include <lug/Graphics/ResourceManager.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Scene/Scene.hpp>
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

void checkReduction(const Readback::Pixels& src, const Readback::Pixels& dst, bool srgb, bool weighted) {
    for (unsigned y = 0; y < dst.height; ++y) for (unsigned x = 0; x < dst.width; ++x) {
        for (unsigned c = 0; c < 4; ++c) {
            double value = 0, premultiplied = 0, opacity = 0;
            for (unsigned j = 0; j < src.height; ++j) for (unsigned i = 0; i < src.width; ++i) {
                const auto offset = 4 * (i + j * src.width);
                double v = src.bytes[offset + c] / 255.;
                if (srgb && c != 3) v = v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
                const double area = overlap(x, dst.width, i, src.width) * overlap(y, dst.height, j, src.height);
                const double alpha = src.bytes[offset + 3] / 255.;
                value += v * area;
                premultiplied += v * alpha * area;
                opacity += alpha * area;
            }
            value = weighted && srgb && c != 3 && opacity > 0 ? premultiplied / opacity : value * dst.width * dst.height;
            if (srgb && c != 3) value = value <= .0031308 ? value * 12.92 : 1.055 * std::pow(value, 1 / 2.4) - .055;
            CHECK(std::abs(dst.bytes[4 * (x + y * dst.width) + c] - std::round(value * 255)) <= 1);
        }
    }
}

void check(Renderer& renderer, unsigned w, unsigned h, bool srgb, bool generate = true, bool weighted = false) {
    std::vector<uint8_t> data(w * h * 4);
    for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
        auto* p = &data[4 * (y * w + x)];
        p[0] = p[3] = (x + y) % 2 ? 255 : 0;
        p[1] = x == w - 1 ? 255 : 0;
        p[2] = y == h - 1 ? 255 : uint8_t((x * 13 + y * 9) % 256);
    }
    lug::Graphics::Builder::Texture builder(renderer);
    builder.setGenerateMipmaps(generate);
    builder.setAlphaWeightedMipmaps(weighted);
    // The default nearest filter must ignore a bilinear coverage request.
    if (weighted) builder.setAlphaCoverageCutoff(.5f);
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
        checkReduction(previous, next, srgb, weighted);
        previous = std::move(next);
    }
    CHECK(previous.width == 1 && previous.height == 1);
    std::cout << "PASS compute" << (srgb ? " sRGB " : " UNORM ") << w << "x" << h
              << ", levels=" << image.getMipLevels() << ", red=" << int(previous.bytes[0])
              << ", alpha=" << int(previous.bytes[3]) << '\n';
}

// Integrate at independent UV positions, with a finer grid than the compute pass.
double coverage(const Readback::Pixels& p, double cutoff, bool repeat) {
    const auto alpha = [&](int x, int y) {
        const auto address = [repeat](int i, int n) { return repeat ? (i + n) % n : std::max(0, std::min(i, n - 1)); };
        return p.bytes[4 * (address(x, p.width) + p.width * address(y, p.height)) + 3] / 255.;
    };
    unsigned count = 0;
    for (unsigned j = 0; j < p.height * 16; ++j) for (unsigned i = 0; i < p.width * 16; ++i) {
        const double u = (i + .5) / 16 - .5, v = (j + .5) / 16 - .5;
        const int x = int(std::floor(u)), y = int(std::floor(v));
        const auto row = [&](int k) { return alpha(x, k) * (1 - (u - x)) + alpha(x + 1, k) * (u - x); };
        if (row(y) * (1 - (v - y)) + row(y + 1) * (v - y) >= cutoff) ++count;
    }
    return count / (256. * p.width * p.height);
}

void checkCoverage(Renderer& renderer, bool repeat) {
    constexpr unsigned width = 63, height = 49;
    std::vector<uint8_t> pixels(width * height * 4);
    for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
        auto* p = &pixels[4 * (x + y * width)];
        p[0] = uint8_t(3 * x);
        p[1] = uint8_t(4 * y);
        p[2] = 157;
        const unsigned band = (x + y / 3) % 13;
        p[3] = band < 5 ? 255 : (repeat && band == 5 ? 96 : 0);
    }
    const auto make = [&](float cutoff) {
        lug::Graphics::Builder::Texture builder(renderer);
        builder.setGenerateMipmaps(true);
        builder.setAlphaWeightedMipmaps(true);
        builder.setMinFilter(Render::Texture::Filter::Linear);
        builder.setAlphaCoverageCutoff(cutoff);
        if (repeat) {
            builder.setWrapS(Render::Texture::WrappingMode::Repeat);
            builder.setWrapT(Render::Texture::WrappingMode::Repeat);
        }
        CHECK(builder.addLayer(width, height, Format::R8G8B8A8_SRGB, pixels.data()));
        return builder.build();
    };
    const auto original = make(0);
    CHECK(original);
    const auto& plain = static_cast<const Render::Texture&>(*original.get()).getImage();
    const auto& device = renderer.getDevice();
    for (float cutoff : {.25f, .5f, .75f}) {
        const auto corrected = make(cutoff);
        CHECK(corrected);
        const auto& image = static_cast<const Render::Texture&>(*corrected.get()).getImage();
        const auto base = read(device, image, 0);
        CHECK(base.bytes == pixels);
        const double target = coverage(base, cutoff, repeat);
        double before = 0, after = 0;
        for (unsigned i = 1; i < image.getMipLevels(); ++i) {
            const auto a = read(device, plain, i);
            const auto b = read(device, image, i);
            for (size_t k = 0; k < a.bytes.size(); ++k) {
                if (k % 4 != 3 || a.bytes[k] == 0 || a.bytes[k] == 255 || i + 1 == image.getMipLevels()) {
                    CHECK(a.bytes[k] == b.bytes[k]);
                }
            }
            if (i + 1 == image.getMipLevels()) continue; // The terminal average was checked byte for byte above.
            before += std::abs(coverage(a, cutoff, repeat) - target);
            after += std::abs(coverage(b, cutoff, repeat) - target);
        }
        std::cout << "Coverage " << cutoff << " repeat=" << repeat << " absolute error sum " << before << " -> " << after << '\n';
        CHECK(after < before * .8);
    }
}

void checkCutout(Renderer& renderer) {
    // Each pair reduces to one texel. Hidden magenta, zero alpha, faint alpha and opaque colors.
    const uint8_t pixels[]{
        0, 255, 0, 255, 255, 0, 255, 0,   255, 0, 0, 0, 0, 0, 255, 0,
        255, 0, 0, 1, 0, 0, 255, 2,       255, 0, 0, 255, 0, 0, 255, 255
    };
    auto reduce = [&](bool weighted) {
        lug::Graphics::Builder::Texture builder(renderer);
        builder.setGenerateMipmaps(true);
        builder.setAlphaWeightedMipmaps(weighted);
        CHECK(builder.addLayer(8, 1, Format::R8G8B8A8_SRGB, pixels));
        auto texture = builder.build();
        CHECK(texture);
        return read(renderer.getDevice(), static_cast<const Render::Texture&>(*texture.get()).getImage(), 1);
    };
    const auto mask = reduce(true);
    const auto ordinary = reduce(false);
    CHECK(mask.bytes.size() == 16 && ordinary.bytes.size() == 16);
    CHECK(mask.bytes[0] == 0 && mask.bytes[1] == 255 && mask.bytes[2] == 0);
    CHECK(ordinary.bytes[0] > 180 && ordinary.bytes[1] > 180 && ordinary.bytes[2] > 180);
    CHECK(std::abs(int(mask.bytes[8]) - 156) <= 1 && mask.bytes[9] == 0 && std::abs(int(mask.bytes[10]) - 213) <= 1);
    for (size_t i = 0; i < 16; ++i) {
        if (i % 4 == 3 || (i >= 4 && i < 8) || i >= 12) CHECK(mask.bytes[i] == ordinary.bytes[i]);
    }
    std::cout << "PASS cutout RGB, zero/low alpha, opaque footprints and unchanged alpha\n";
}

void checkTextureRoles(Renderer& renderer, const char* fixture) {
    namespace G = lug::Graphics;
    G::GltfLoader loader(renderer);
    auto scene = G::Resource::SharedPtr<G::Scene::Scene>::cast(loader.loadFile(fixture));
    CHECK(scene && scene->getRoot().getChildren().size() == 1);
    const auto* node = static_cast<G::Scene::Node*>(scene->getRoot().getChildren()[0]);
    CHECK(node->getMeshInstance());
    const auto& materials = node->getMeshInstance()->materials;
    CHECK(materials.size() == 5);
    const auto* plain = materials[0]->getBaseColorTexture().texture.get();
    const auto* mask = materials[1]->getBaseColorTexture().texture.get();
    const auto* data = materials[1]->getOcclusionTexture().texture.get();
    CHECK(plain && mask && data && plain != mask);
    CHECK(plain == materials[1]->getEmissiveTexture().texture.get());
    CHECK(mask != materials[2]->getBaseColorTexture().texture.get());
    CHECK(mask == materials[4]->getBaseColorTexture().texture.get()); // 0.125 / 0.5 == 0.25
    CHECK(plain == materials[3]->getBaseColorTexture().texture.get());
    CHECK(data->getFormat() == Format::R8G8B8A8_UNORM);
    CHECK(plain->getFormat() == Format::R8G8B8A8_SRGB && mask->getFormat() == plain->getFormat());

    // One opaque green texel and three transparent magenta texels.
    const auto& image = static_cast<const Render::Texture&>(*mask).getImage();
    const auto mip = read(renderer.getDevice(), image, 1);
    CHECK(mip.bytes.size() == 4);
    CHECK(mip.bytes[0] == 0 && mip.bytes[1] == 255 && mip.bytes[2] == 0 && mip.bytes[3] == 64);
    std::cout << "PASS glTF shared texture roles and cutoffs\n";
}

void checkRejected(Renderer& renderer, const char* name, uint32_t width, uint32_t height, Format format, bool coverageEnabled = false) {
    const auto memory = API::DeviceMemory::getStats();
    const auto resources = renderer.getResourceManager()->getStats().total;
    const auto sets = renderer.getDescriptorSetAllocator().getStats().descriptorSets;
    const std::vector<uint8_t> pixels(size_t(width) * height * 4);
    lug::Graphics::Builder::Texture builder(renderer);
    builder.setName(name);
    builder.setAlphaWeightedMipmaps(coverageEnabled);
    if (coverageEnabled) {
        builder.setMinFilter(Render::Texture::Filter::Linear);
        builder.setAlphaCoverageCutoff(.5f);
    }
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
    checkRejected(renderer, "missing-coverage", 7, 5, Format::R8G8B8A8_SRGB, true);
    check(renderer, 7, 5, true, true, true);
    std::cout << "PASS single level, explicit levels, missing shader, retry and pipeline reuse\n";
}

void run(const char* root, const char* fixture) {
    const bool shader = fixture != nullptr;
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
    // Same image and pipeline with different filter policies. UNORM must ignore the request.
    check(renderer, 7, 5, true, true, true);
    check(renderer, 1, 17, true, true, true);
    check(renderer, 7, 5, false, true, true);
    check(renderer, 7, 5, true, false, true);
    checkCutout(renderer);
    checkCoverage(renderer, false);
    checkCoverage(renderer, true);
    checkTextureRoles(renderer, fixture);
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
        CHECK(argc == 3);
        run(argv[1], argv[2]);
        run(argv[1], nullptr);
        const auto stats = API::DeviceMemory::getStats();
        CHECK(stats.live == 0 && stats.bytes == 0);
    } catch (const std::exception& error) {
        std::cerr << "Mipmaps failed at " << error.what() << '\n';
        return 1;
    }
    return 0;
}
