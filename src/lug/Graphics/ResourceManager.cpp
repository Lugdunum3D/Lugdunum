#include <lug/Graphics/ResourceManager.hpp>

#include <lug/Graphics/GltfLoader.hpp>
#include <lug/Graphics/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {

ResourceManager::ResourceManager(Renderer& renderer) : _renderer(renderer) {
    if (_renderer.getType() == Renderer::Type::Vulkan) {
        _loaders["gltf"] = std::make_unique<GltfLoader>(_renderer);
        _loaders["glb"] = std::make_unique<GltfLoader>(_renderer);
    }
}

ResourceManager::Stats ResourceManager::getStats() const {
    std::lock_guard<std::mutex> lock(_mutex);
    Stats stats;
    stats.total = _resources.size();
    for (const auto& resource : _resources) {
        switch (resource->getType()) {
        case Resource::Type::Material: ++stats.materials; break;
        case Resource::Type::Texture: ++stats.textures; break;
        case Resource::Type::SkyBox: ++stats.skyBoxes; break;
        case Resource::Type::Pipeline: ++stats.pipelines; break;
        default: break;
        }
    }
    return stats;
}

Resource::SharedPtr<Resource> ResourceManager::loadFile(const std::string& filename) {
    std::string::size_type extensionPos = filename.find_last_of(".");
    if (extensionPos == std::string::npos) {
        LUG_LOG.error("ResourceManager: Can't find extension of the filename {}", filename);
        return nullptr;
    }

    std::string extension = filename.substr(extensionPos + 1);

    auto loader = _loaders.find(extension);
    if (loader == _loaders.end()) {
        LUG_LOG.error("ResourceManager: Can't find loader for extension {}", extension);
        return nullptr;
    }

    return loader->second->loadFile(filename);
}

} // Graphics
} // lug
