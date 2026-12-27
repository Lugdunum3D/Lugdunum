#include "SphereMesh.hpp"

#include <cmath>
#include <lug/Graphics/Builder/Mesh.hpp>
#include <lug/Math/Constant.hpp>

namespace materials {

SphereMesh::SphereMesh() {
    constexpr uint32_t segments = 64;
    constexpr uint32_t stride = segments + 1;
    constexpr uint32_t vertexCount = (segments - 1) * stride + 2 * segments;
    static_assert(vertexCount <= UINT16_MAX, "Sphere indices must fit in 16 bits");
    positions.reserve(vertexCount);
    tangents.reserve(vertexCount);
    texCoords.reserve(vertexCount);
    indices.reserve(6 * segments * (segments - 1));

    const auto vertex = [this](float u, float v, float radius, float height) {
        // Match both copies of the seam exactly, including their tangent frames.
        const float angle = u == 1.f ? 0.f : u * 2.f * lug::Math::pi<float>();
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        positions.push_back({radius * c, height, radius * s});
        tangents.push_back({-s, 0.f, c, 1.f});
        texCoords.push_back({u, v});
    };
    const auto triangle = [this](uint32_t a, uint32_t b, uint32_t c) {
        indices.push_back(static_cast<uint16_t>(a));
        indices.push_back(static_cast<uint16_t>(b));
        indices.push_back(static_cast<uint16_t>(c));
    };

    for (uint32_t row = 1; row < segments; ++row) {
        const float v = float(row) / segments;
        const float latitude = v * lug::Math::pi<float>();
        const float radius = std::sin(latitude);
        const float height = std::cos(latitude);
        for (uint32_t col = 0; col <= segments; ++col) {
            vertex(float(col) / segments, v, radius, height);
        }
        if (row > 1) {
            for (uint32_t col = 0; col < segments; ++col) {
                const auto top = (row - 2) * stride + col;
                const auto bottom = top + stride;
                triangle(top, top + 1, bottom);
                triangle(top + 1, bottom + 1, bottom);
            }
        }
    }

    // One triangle per wedge at each pole avoids zero-area triangles.
    constexpr uint32_t lastRing = (segments - 2) * stride;
    for (uint32_t col = 0; col < segments; ++col) {
        const float u = (float(col) + 0.5f) / segments;
        const auto north = static_cast<uint32_t>(positions.size());
        vertex(u, 0.f, 0.f, 1.f);
        vertex(u, 1.f, 0.f, -1.f);
        triangle(north, col + 1, col);
        triangle(lastRing + col, lastRing + col + 1, north + 1);
    }
}

lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Mesh> SphereMesh::build(lug::Graphics::Renderer& renderer) const {
    using Primitive = lug::Graphics::Render::Mesh::PrimitiveSet;
    using Attribute = Primitive::Attribute::Type;
    lug::Graphics::Builder::Mesh builder{renderer};
    builder.setName("Unit sphere");
    auto* primitive = builder.addPrimitiveSet();
    primitive->setMode(Primitive::Mode::Triangles);
    const auto addBuffer = [primitive](Attribute type, const auto& values) {
        primitive->addAttributeBuffer(values.data(), sizeof(values[0]), static_cast<uint32_t>(values.size()), type);
    };
    addBuffer(Attribute::Indice, indices);
    addBuffer(Attribute::Position, positions);
    addBuffer(Attribute::Normal, positions); // The unit sphere's normals are its positions.
    addBuffer(Attribute::Tangent, tangents);
    addBuffer(Attribute::TexCoord, texCoords);
    return builder.build();
}

} // namespace materials
