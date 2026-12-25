#pragma once

#include <cstddef>
#include <map>
#include <vector>
#include <lug/Graphics/Render/Material.hpp>

namespace lug {
namespace Graphics {
class Renderer;
}
}

class HelmetMaterials {
public:
    using Grid = std::vector<lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Material>>;

    const Grid* getUnique(lug::Graphics::Renderer& renderer, const lug::Graphics::Render::Material& source,
                          std::size_t side);

private:
    // The same cell index has different PBR factors in different grid sizes.
    std::map<std::size_t, Grid> _grids;
};
