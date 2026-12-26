#include <lug/Graphics/Builder/Mesh.hpp>

#include <cmath>
#include <cstring>
#include <limits>
#include <lug/Graphics/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Builder {

Mesh::Mesh(Renderer& renderer) : _renderer(renderer) {}

void Mesh::PrimitiveSet::addAttributeBuffer(const void* data, uint32_t elementSize, uint32_t elementsCount, Render::Mesh::PrimitiveSet::Attribute::Type type) {
    using Attribute = Render::Mesh::PrimitiveSet::Attribute;
    if (!data || !elementSize || !elementsCount || elementsCount > (std::numeric_limits<uint32_t>::max)() / elementSize) {
        LUG_LOG.error("Mesh::PrimitiveSet::addAttributeBuffer Invalid attribute buffer");
        return;
    }

    Attribute attribute;

    attribute.type = type;
    attribute.buffer.size = elementSize * elementsCount;
    attribute.buffer.data = new char[attribute.buffer.size];
    attribute.buffer.elementsCount = elementsCount;

    std::memcpy(attribute.buffer.data, static_cast<const char*>(data), attribute.buffer.size);

    // Raw position buffers contain tightly packed float triples, with no alignment guarantee.
    if (type == Attribute::Type::Position && !_localBounds.isValid() && elementSize == 3 * sizeof(float)) {
        for (uint32_t i = 0; i < elementsCount; ++i) {
            float xyz[3];
            std::memcpy(xyz, attribute.buffer.data + i * elementSize, sizeof(xyz));
            if (!std::isfinite(xyz[0]) || !std::isfinite(xyz[1]) || !std::isfinite(xyz[2])) {
                // Never use a partial box for culling.
                _localBounds = {};
                break;
            }
            _localBounds.expand({xyz[0], xyz[1], xyz[2]});
        }
    }

    _attributes.push_back(std::move(attribute));
}

Resource::SharedPtr<Render::Mesh> Mesh::build() {
    switch (_renderer.getType()) {
        case Renderer::Type::Vulkan:
            return lug::Graphics::Vulkan::Builder::Mesh::build(*this);
    }

    return nullptr;
}

} // Builder
} // Graphics
} // lug
