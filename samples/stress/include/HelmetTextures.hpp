#pragma once

#include <cstddef>
#include <vector>
#include <lug/Graphics/Render/Texture.hpp>

namespace lug {
namespace Graphics {
class Renderer;
}
}

class HelmetTextures {
public:
    using Texture = lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Texture>;

    bool prepare(lug::Graphics::Renderer& renderer, std::size_t count);
    const Texture& operator[](std::size_t index) const { return _textures[index]; }

private:
    // The paint follows the helmet index across every grid size.
    std::vector<Texture> _textures;
};
