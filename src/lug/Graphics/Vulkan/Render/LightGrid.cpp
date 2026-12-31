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

} // namespace

void LightGrid::build(const std::vector<::lug::Graphics::Render::Light::Data>& lights,
                      const Math::Mat4x4f& view, const Math::Mat4x4f& projection,
                      float nearDepth, float farDepth, float width, float height) {
    header = {};
    coveredTiles = 0;
    masks.clear();
    if (lights.empty() || lights.size() > maskBudget * 8 || !(width > 0 && height > 0 &&
        width <= 65536 && height <= 65536 && nearDepth > 0 && farDepth > nearDepth) ||
        projection(3, 2) != -1.f || projection(3, 3) != 0.f || projection(3, 0) != 0.f || projection(3, 1) != 0.f) {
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
    // For each boundary, precompute the world-space length of its plane
    // normal. Its product with the light radius is the sphere support even
    // for a scaled camera. Clip W is positive camera depth in this projection.
    boundaries.clear();
    const auto axis = [&](uint8_t row, uint32_t count, float extent) {
        const auto boundary = [&](float pixel) {
            const float ndc = 2.f * pixel / extent - 1.f;
            const auto coefficient = [&](uint8_t i) {
                return (row ? -clip(1, i) : clip(0, i)) - ndc * clip(3, i);
            };
            const float x = coefficient(0), y = coefficient(1), z = coefficient(2);
            boundaries.push_back({ndc, std::sqrt(x*x + y*y + z*z)});
        };
        for (uint32_t tile = 0; tile < count; ++tile) {
            // Enlarge by a pixel to cover edge samples and rounding.
            boundary(tile * tileSize - 1.f);
            boundary((tile + 1) * tileSize + 1.f);
        }
    };
    axis(0, columns, width);
    axis(1, rows, height);
    const float dx = clip(3, 0), dy = clip(3, 1), dz = clip(3, 2);
    const float depthScale = std::sqrt(dx*dx + dy*dy + dz*dz);
    const auto slice = [&](float d) {
        const float index = std::log2(std::max(d, nearDepth) / nearDepth) * scale;
        return static_cast<uint32_t>(std::min(index, float(slices - 1)));
    };

    for (uint32_t i = 0; i < lights.size(); ++i) {
        const auto& light = lights[i];
        const auto& p = light.position;
        const auto coordinate = [&](uint8_t row) {
            return clip(row, 0)*p.x() + clip(row, 1)*p.y() + clip(row, 2)*p.z() + clip(row, 3);
        };
        const float depth = coordinate(3);
        const float radius = light.distance + 1.e-5f *
            (1.f + light.distance + std::abs(p.x()) + std::abs(p.y()) + std::abs(p.z()));
        const float reach = radius * depthScale;
        const bool local = light.type >= static_cast<uint32_t>(::lug::Graphics::Render::Light::Type::Point) &&
                           light.distance > 0.f && std::isfinite(reach) && std::isfinite(depth);
        const uint32_t bit = 1u << (i % 32);
        const auto mark = [&](uint32_t begin, uint32_t end, float centre) {
            uint32_t hits = 0;
            for (uint32_t j = begin; j < end; ++j) {
                const auto& lo = boundaries[2*j];
                const auto& hi = boundaries[2*j + 1];
                if (local && (centre - lo.ndc * depth < -radius * lo.support ||
                              centre - hi.ndc * depth >  radius * hi.support)) {
                    continue;
                }
                axes[j * words + i / 32] |= bit;
                ++hits;
            }
            return hits;
        };
        const auto x = mark(0, columns, coordinate(0));
        const auto y = mark(columns, columns + rows, -coordinate(1)); // vertex shader flips Y
        coveredTiles += x * y;
        if (!x || !y) continue;
        const auto first = local ? slice(depth - reach) : 0u;
        const auto last = local ? slice(depth + reach) : slices - 1;
        for (uint32_t j = first; j <= last; ++j) {
            masks[(tiles + j) * words + i / 32] |= bit;
        }
    }
    for (uint32_t y = 0; y < rows; ++y) {
        for (uint32_t x = 0; x < columns; ++x) {
            for (uint32_t w = 0; w < words; ++w) {
                masks[(y * columns + x) * words + w] = axes[x * words + w] & axes[(columns + y) * words + w];
            }
        }
    }
}

} // Render
} // Vulkan
} // Graphics
} // lug
