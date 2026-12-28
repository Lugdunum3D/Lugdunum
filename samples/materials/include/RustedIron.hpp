#pragma once

#include <array>
#include <lug/Graphics/Render/Material.hpp>

namespace lug {
namespace Graphics {
class Renderer;
}
}

namespace materials {

struct RustedIron {
    enum Map : unsigned {
        BaseColor = 1u,
        MetallicRoughness = 2u,
        Normal = 4u,
        All = BaseColor | MetallicRoughness | Normal
    };

    bool load(lug::Graphics::Renderer& renderer);

    // One immutable material per combination. The textures are shared.
    std::array<lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Material>, All + 1> variants;
};

} // namespace materials
