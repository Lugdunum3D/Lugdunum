#pragma once

#include <cstdint>
#include <vector>
#include <lug/Graphics/Render/Mesh.hpp>
#include <lug/Math/Vector.hpp>

namespace lug {
namespace Graphics {
class Renderer;
}
}

namespace materials {

// Unit sphere with a split UV seam and one tangent frame per polar wedge.
struct SphereMesh {
    SphereMesh();
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Mesh> build(lug::Graphics::Renderer& renderer) const;

    std::vector<lug::Math::Vec3f> positions;
    std::vector<lug::Math::Vec4f> tangents;
    std::vector<lug::Math::Vec2f> texCoords;
    std::vector<uint16_t> indices;
};

} // namespace materials
