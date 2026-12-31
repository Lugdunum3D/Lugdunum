#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Math/Matrix.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

// CPU scratch for one view. Indices always refer to the unmodified queue.
struct LightGrid {
    // std430 lightGridBlock. Zero words selects the exhaustive shader path.
    struct Header {
        uint32_t words, columns, rows, slices;
        float originX, originY, nearDepth, depthScale;
    } header{};
    static_assert(sizeof(Header) == 32 && offsetof(Header, originX) == 16, "Invalid light grid layout");

    // Number of light/tile pairs before the depth test.
    uint32_t coveredTiles{0};
    std::vector<uint32_t> masks; // row-major tiles, then depth slices

    LUG_GRAPHICS_API void build(const std::vector<::lug::Graphics::Render::Light::Data>& lights,
                                const Math::Mat4x4f& view, const Math::Mat4x4f& projection,
                                float nearDepth, float farDepth, float width, float height);

private:
    struct Boundary {
        float ndc, support;
    };
    std::vector<Boundary> boundaries;
    std::vector<uint32_t> axes;
};

} // Render
} // Vulkan
} // Graphics
} // lug
