#pragma once

#include <cstddef>
#include <vector>
#include <lug/Graphics/RenderStats.hpp>

namespace lug {
namespace Graphics {
namespace Render {

/// One visibility query. Indices refer to the current extraction, in scene order.
/// Visibility precedes material filtering and queue construction.
struct Visibility {
    std::vector<std::size_t> primitiveIndices;
    RenderStats::Culling stats{}; // queueBuildTimeMs stays zero until a queue is built.
};

} // Render
} // Graphics
} // lug
