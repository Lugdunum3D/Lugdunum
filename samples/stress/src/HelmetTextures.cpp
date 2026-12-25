#include "HelmetTextures.hpp"

#include <array>
#include <cstdint>
#include <random>
#include <string>
#include <lug/Graphics/Builder/Texture.hpp>
#include <lug/System/Clock.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace {
constexpr uint32_t resolution = 64;
using Pixel = std::array<unsigned char, 4>;
using Image = std::array<Pixel, resolution * resolution>;

void paintHelmet(Image& pixels, uint32_t index) {
    constexpr Pixel colors[] = {
        {224, 52, 36, 255}, {12, 164, 170, 255}, {237, 152, 20, 255}, {42, 94, 206, 255},
        {186, 58, 110, 255}, {115, 156, 63, 255}, {142, 84, 192, 255}, {228, 95, 29, 255}
    };
    constexpr Pixel graphite{28, 38, 51, 255};
    constexpr Pixel ivory{229, 224, 203, 255};

    // Use a local seed so visiting the grids in another order gives the same paint.
    std::minstd_rand random(index + 1);
    Pixel paint = colors[random() % 8];
    for (int channel = 0; channel < 3; ++channel) {
        paint[channel] += static_cast<unsigned char>(random() % 18);
    }
    const auto pattern = random() % 4;
    const auto phase = random() % resolution;
    std::array<Pixel, 64> patches;
    if (pattern == 3) {
        for (auto& patch : patches) {
            const auto tone = random() % 8;
            patch = tone < 5 ? paint : tone < 7 ? graphite : ivory;
        }
    }

    for (uint32_t y = 0; y < resolution; ++y) {
        for (uint32_t x = 0; x < resolution; ++x) {
            const auto u = (x + phase) % resolution;
            auto& pixel = pixels[y * resolution + x];
            switch (pattern) {
                case 0: { // Diagonal bands with a narrow border.
                    const auto stripe = (u + y) % 32;
                    pixel = stripe < 7 ? graphite : stripe < 10 ? ivory : paint;
                    break;
                }
                case 1: // Checkerboard.
                    pixel = (u / 16 + y / 16) % 2 ? paint : graphite;
                    break;
                case 2: // Twin racing stripes.
                    pixel = (u >= 20 && u < 28) || (u >= 36 && u < 44) ? ivory : paint;
                    break;
                default: // Digital camouflage.
                    pixel = patches[(y / 8) * 8 + u / 8];
                    break;
            }
        }
    }
}
} // namespace

bool HelmetTextures::prepare(lug::Graphics::Renderer& renderer, std::size_t count) {
    using namespace lug::Graphics;
    const auto previous = _textures.size();
    if (previous >= count) {
        return true;
    }

    lug::System::Clock clock;
    _textures.reserve(count);
    Image pixels;
    for (auto i = previous; i < count; ++i) {
        paintHelmet(pixels, static_cast<uint32_t>(i));
        Builder::Texture builder(renderer);
        builder.setName("helmet_paint_" + std::to_string(i));
        builder.setMagFilter(Render::Texture::Filter::Linear);
        builder.setMinFilter(Render::Texture::Filter::Linear);
        if (!builder.addLayer(resolution, resolution, Render::Texture::Format::R8G8B8A8_UNORM, pixels.front().data())) {
            return false;
        }
        auto texture = builder.build();
        if (!texture) {
            return false;
        }
        _textures.push_back(texture);
    }
    LUG_LOG.info("Stress: generated and uploaded {} base textures in {:.2f} ms ({} cached)",
                 count - previous, clock.getElapsedTime().getMilliseconds<float>(), _textures.size());
    return true;
}
