#include <lug/Graphics/Vulkan/Render/LightGrid.hpp>

#include <algorithm>
#include <cmath>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

namespace {

constexpr uint32_t tileSize = 64; // pixels, also used in forward/shader.frag
constexpr uint32_t slices = 128;
constexpr uint32_t maskBudget = 1024 * 1024; // bytes per image, otherwise keep the full list

// Plane in world space, so the support radius also works for scaled cameras.
struct Plane {
    float x, y, z, w, length;

    float distance(const Math::Vec3f& p) const {
        return x * p.x() + y * p.y() + z * p.z() + w;
    }
};

void buildAxis(uint32_t* masks, uint32_t count, uint32_t words, const Math::Mat4x4f& clip,
               unsigned axis, float extent, const std::vector<::lug::Graphics::Render::Light::Data>& lights) {
    // Inward on the lower boundary. The vertex shader flips clip Y.
    const auto boundary = [&](float pixel) {
        const float ndc = 2.f * pixel / extent - 1.f;
        const auto coefficient = [&](uint8_t i) {
            return (axis ? -clip(1, i) : clip(0, i)) - ndc * clip(3, i);
        };
        const float x = coefficient(0), y = coefficient(1), z = coefficient(2);
        return Plane{x, y, z, coefficient(3), std::sqrt(x*x + y*y + z*z)};
    };

    for (uint32_t tile = 0; tile < count; ++tile) {
        // Include edge samples even when MSAA shades at the pixel centre.
        const auto lo = boundary(tile * tileSize - 1.f);
        const auto hi = boundary((tile + 1) * tileSize + 1.f);
        for (uint32_t i = 0; i < lights.size(); ++i) {
            const auto& light = lights[i];
            const auto& p = light.position;
            const float radius = light.distance + 1.e-5f * (1.f + std::abs(p.x()) + std::abs(p.y()) + std::abs(p.z()));
            if (light.distance > 0.f && (lo.distance(p) < -radius * lo.length || hi.distance(p) > radius * hi.length)) {
                continue;
            }
            masks[tile * words + i / 32] |= 1u << (i % 32);
        }
    }
}

} // namespace

void LightGrid::build(const std::vector<::lug::Graphics::Render::Light::Data>& lights,
                      const Math::Mat4x4f& view, const Math::Mat4x4f& projection,
                      float nearDepth, float farDepth, float width, float height) {
    header = {};
    masks.clear();
    if (lights.empty() || lights.size() > maskBudget * 8 || !(width > 0 && height > 0 &&
        width <= 65536 && height <= 65536 && nearDepth > 0 && farDepth > nearDepth) ||
        projection(3, 2) != -1.f || projection(3, 3) != 0.f) {
        return;
    }

    const auto words = static_cast<uint32_t>((lights.size() + 31) / 32);
    const auto columns = static_cast<uint32_t>(std::ceil(width / tileSize));
    const auto rows = static_cast<uint32_t>(std::ceil(height / tileSize));
    const auto tiles = columns * rows;
    const float scale = slices / std::log2(farDepth / nearDepth);
    if (words > maskBudget / sizeof(uint32_t) / (tiles + slices) || !std::isfinite(scale) || scale <= 0) {
        return;
    }

    header = {words, columns, rows, slices, 0.f, 0.f, nearDepth, scale};
    masks.resize((tiles + slices) * words);
    axes.assign((columns + rows) * words, 0u);
    const Math::Mat4x4f clip = projection * view;
    buildAxis(axes.data(), columns, words, clip, 0, width, lights);
    buildAxis(axes.data() + columns * words, rows, words, clip, 1, height, lights);
    for (uint32_t y = 0; y < rows; ++y) {
        for (uint32_t x = 0; x < columns; ++x) {
            for (uint32_t w = 0; w < words; ++w) {
                masks[(y * columns + x) * words + w] = axes[x * words + w] & axes[(columns + y) * words + w];
            }
        }
    }

    const float x = -view(2, 0), y = -view(2, 1), z = -view(2, 2);
    const Plane depth{x, y, z, -view(2, 3), std::sqrt(x*x + y*y + z*z)};
    const auto slice = [&](float d) {
        const float index = std::log2(std::max(d, nearDepth) / nearDepth) * scale;
        return static_cast<uint32_t>(std::min(index, float(slices - 1)));
    };
    for (uint32_t i = 0; i < lights.size(); ++i) {
        const auto& light = lights[i];
        uint32_t first = 0, last = slices - 1;
        const auto& p = light.position;
        const float centre = depth.distance(p);
        if (light.distance > 0.f && std::isfinite(centre)) {
            const float radius = depth.length * (light.distance + 1.e-5f *
                (1.f + std::abs(p.x()) + std::abs(p.y()) + std::abs(p.z())));
            first = slice(centre - radius);
            last = slice(centre + radius);
        }
        for (uint32_t j = first; j <= last; ++j) {
            masks[(tiles + j) * words + i / 32] |= 1u << (i % 32);
        }
    }
}

} // Render
} // Vulkan
} // Graphics
} // lug
