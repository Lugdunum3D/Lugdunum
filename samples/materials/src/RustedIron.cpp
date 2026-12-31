#include "RustedIron.hpp"

#include <lug/Graphics/Builder/Material.hpp>
#include <lug/Graphics/Builder/Texture.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace materials {
namespace {
using namespace lug::Graphics;

Resource::SharedPtr<Render::Texture> loadTexture(Renderer& renderer, const char* path, Render::Texture::Format format = Render::Texture::Format::R8G8B8A8_UNORM) {
    Builder::Texture builder{renderer};
    builder.setName(path);
    builder.setGenerateMipmaps(true);
    builder.setMipMapFilter(Render::Texture::Filter::Linear);
    builder.setMagFilter(Render::Texture::Filter::Linear);
    builder.setMinFilter(Render::Texture::Filter::Linear);
    builder.setWrapS(Render::Texture::WrappingMode::Repeat);
    if (!builder.addLayer(path, format)) {
        LUG_LOG.error("Materials: Can't load {}", path);
        return nullptr;
    }
    return builder.build();
}
} // namespace

bool RustedIron::load(lug::Graphics::Renderer& renderer) {
    const auto color = loadTexture(renderer, "textures/rustediron2_basecolor.jpg", Render::Texture::Format::R8G8B8A8_SRGB);
    const auto metalRough = loadTexture(renderer, "textures/rustediron2_metallic_roughness.jpg");
    const auto normal = loadTexture(renderer, "textures/rustediron2_normal.jpg");
    if (!color || !metalRough || !normal) {
        return false;
    }

    for (unsigned mask = 0; mask <= All; ++mask) {
        lug::Graphics::Builder::Material builder{renderer};
        if (mask & BaseColor) {
            builder.setBaseColorTexture(color);
        }
        if (mask & MetallicRoughness) {
            builder.setMetallicRoughnessTexture(metalRough);
        } else {
            // Keep the untextured reference neutral and the highlights readable.
            builder.setMetallicFactor(0.f);
            builder.setRoughnessFactor(0.5f);
        }
        if (mask & Normal) {
            builder.setNormalTexture(normal);
        }
        variants[mask] = builder.build();
        if (!variants[mask]) {
            LUG_LOG.error("Materials: Can't create texture combination {}", mask);
            return false;
        }
    }
    return true;
}

} // namespace materials
