#include "HelmetMaterials.hpp"

#include <lug/Graphics/Builder/Material.hpp>

const HelmetMaterials::Grid* HelmetMaterials::getUnique(lug::Graphics::Renderer& renderer,
                                                        const lug::Graphics::Render::Material& source,
                                                        std::size_t side, bool uniqueTextures) {
    auto& grid = (uniqueTextures ? _texturedGrids : _grids)[side];
    if (grid.size() == side * side) {
        return &grid;
    }

    if (uniqueTextures && !_textures.prepare(renderer, side * side)) {
        return nullptr;
    }

    const auto& constants = source.getConstants();
    const auto& base = source.getBaseColorTexture();
    const auto& metal = source.getMetallicRoughnessTexture();
    const auto& normal = source.getNormalTexture();
    const auto& occlusion = source.getOcclusionTexture();
    const auto& emissive = source.getEmissiveTexture();

    lug::Graphics::Builder::Material builder(renderer);
    builder.setMetallicRoughnessTexture(metal.texture, metal.texCoord);
    builder.setNormalTexture(normal.texture, normal.texCoord, constants.normalTextureScale);
    builder.setOcclusionTexture(occlusion.texture, occlusion.texCoord, constants.occlusionTextureStrength);
    builder.setEmissiveTexture(emissive.texture, emissive.texCoord);
    builder.setEmissiveFactor(constants.emissive);

    grid.reserve(side * side);
    const auto axis = [side](std::size_t index) {
        return side == 1 ? 0.5f : static_cast<float>(index) / static_cast<float>(side - 1);
    };
    for (auto i = grid.size(); i < side * side; ++i) {
        const float x = axis(i % side);
        const float y = axis(i / side);

        // Keep the same PBR sweep in both modes. The generated paint supplies its own color.
        builder.setBaseColorTexture(uniqueTextures ? _textures[i] : base.texture, base.texCoord);
        if (!uniqueTextures) {
            builder.setBaseColorFactor({0.04f + 0.96f * x, 0.32f - 0.12f * x, 1.0f - 0.96f * x, 1.0f});
        }
        builder.setMetallicFactor(x);
        builder.setRoughnessFactor(0.1f + 0.9f * y);
        auto material = builder.build();
        if (!material) {
            return nullptr;
        }
        material->setIrradianceMap(source.getIrradianceMap());
        material->setPrefilteredMap(source.getPrefilteredMap());
        grid.push_back(material);
    }
    return &grid;
}
