#include <lug/Graphics/GltfLoader.hpp>

#include <cstring>
#include <limits>
#include <gltf2/Exceptions.hpp>

#include <lug/System/Logger/Logger.hpp>
#include <lug/Graphics/Builder/Scene.hpp>
#include <lug/Graphics/Builder/Material.hpp>
#include <lug/Graphics/Builder/Mesh.hpp>
#include <lug/Graphics/Builder/Texture.hpp>
#include <lug/Graphics/Scene/Scene.hpp>

namespace lug {
namespace Graphics {

GltfLoader::GltfLoader(Renderer& renderer): Loader(renderer) {}

// The mesh builder expects one tightly packed buffer per attribute.
static const char* getBufferViewData(const gltf2::Asset& asset, const gltf2::Accessor& accessor,
                                     uint32_t elementSize, std::vector<char>& packed) {
    if (accessor.bufferView < 0 || static_cast<size_t>(accessor.bufferView) >= asset.bufferViews.size()) {
        LUG_LOG.error("GltfLoader::createMesh Invalid or missing buffer view");
        return nullptr;
    }
    const auto& view = asset.bufferViews[accessor.bufferView];
    if (view.buffer >= asset.buffers.size() || !accessor.count || !elementSize) {
        LUG_LOG.error("GltfLoader::createMesh Invalid buffer or empty accessor");
        return nullptr;
    }

    const auto& buffer = asset.buffers[view.buffer];
    const uint32_t stride = view.byteStride ? view.byteStride : elementSize;
    const uint64_t end = uint64_t(accessor.byteOffset) + uint64_t(accessor.count - 1) * stride + elementSize;
    if (!buffer.data || stride < elementSize || end > view.byteLength ||
        uint64_t(view.byteOffset) + view.byteLength > buffer.byteLength) {
        LUG_LOG.error("GltfLoader::createMesh Invalid buffer range or stride");
        return nullptr;
    }

    const char* data = buffer.data + view.byteOffset + accessor.byteOffset;
    if (stride == elementSize) {
        return data;
    }

    packed.resize(accessor.count * elementSize);
    for (uint32_t i = 0; i < accessor.count; ++i) {
        std::memcpy(packed.data() + i * elementSize, data + i * stride, elementSize);
    }
    return packed.data();
}

static Math::Geometry::BoundingBoxf getPositionBounds(const gltf2::Accessor& accessor) {
    if (accessor.min.size() != 3 || accessor.max.size() != 3) {
        return {};
    }

    Math::Vec3f lower;
    Math::Vec3f upper;
    for (uint8_t i = 0; i < 3; ++i) {
        if (accessor.min[i] < (std::numeric_limits<float>::lowest)() ||
            accessor.max[i] > (std::numeric_limits<float>::max)()) {
            return {};
        }
        lower(i) = static_cast<float>(accessor.min[i]);
        upper(i) = static_cast<float>(accessor.max[i]);
    }
    return {lower, upper};
}

static uint32_t getAttributeSize(const gltf2::Accessor& accessor) {
    uint32_t componentSize = 0;
    switch (accessor.componentType) {
        case gltf2::Accessor::ComponentType::Byte:
            componentSize = sizeof(char);
            break;
        case gltf2::Accessor::ComponentType::UnsignedByte:
            componentSize = sizeof(unsigned char);
            break;
        case gltf2::Accessor::ComponentType::Short:
            componentSize = sizeof(short);
            break;
        case gltf2::Accessor::ComponentType::UnsignedShort:
            componentSize = sizeof(unsigned short);
            break;
        case gltf2::Accessor::ComponentType::UnsignedInt:
            componentSize = sizeof(unsigned int);
            break;
        case gltf2::Accessor::ComponentType::Float:
            componentSize = sizeof(float);
            break;
    }

    // Mutliply the componentSize according to the type
    switch (accessor.type) {
        case gltf2::Accessor::Type::Scalar:
            return componentSize;
        case gltf2::Accessor::Type::Vec2:
            return componentSize * 2;
        case gltf2::Accessor::Type::Vec3:
            return componentSize * 3;
        case gltf2::Accessor::Type::Vec4:
            return componentSize * 4;
        case gltf2::Accessor::Type::Mat2:
            return componentSize * 4;
        case gltf2::Accessor::Type::Mat3:
            return componentSize * 9;
        case gltf2::Accessor::Type::Mat4:
            return componentSize * 16;
    }

    return componentSize;
}

Resource::SharedPtr<Render::Texture> GltfLoader::createTexture(
    Renderer& renderer, const gltf2::Asset& asset, LoadedAssets& loadedAssets, int32_t index, TextureUsage usage, float cutoff) {
    if (index < 0 || size_t(index) >= asset.textures.size()) return nullptr;
    const auto& gltfTexture = asset.textures[index];
    if (gltfTexture.source < 0 || size_t(gltfTexture.source) >= asset.images.size() ||
        gltfTexture.sampler < -1 || (gltfTexture.sampler >= 0 && size_t(gltfTexture.sampler) >= asset.samplers.size())) {
        return nullptr;
    }

    using MinFilter = gltf2::Sampler::MinFilter;
    const auto minFilter = gltfTexture.sampler == -1 ? MinFilter::None : asset.samplers[gltfTexture.sampler].minFilter;
    const bool mipmapped = minFilter != MinFilter::Nearest && minFilter != MinFilter::Linear;
    const bool srgb = usage != TextureUsage::Data;
    const bool weighted = mipmapped && usage == TextureUsage::MaskedColor;

    // A bilinear coverage estimate does not describe nearest-neighbour cutouts.
    if (minFilter == MinFilter::NearestMipMapLinear || minFilter == MinFilter::NearestMipMapNearest) cutoff = 0.0f;
    auto& variants = loadedAssets.textures[index];
    if (weighted && variants.color && variants.color->getWidth() == 1 && variants.color->getHeight() == 1) {
        return variants.color;
    }
    auto& cached = !srgb ? variants.data : (weighted ? variants.maskedColors[cutoff] : variants.color);
    if (cached) return cached;

    Builder::Texture textureBuilder(renderer);
    const auto format = srgb ? Render::Texture::Format::R8G8B8A8_SRGB : Render::Texture::Format::R8G8B8A8_UNORM;
    if (!textureBuilder.addLayer(asset.images[gltfTexture.source].uri, format)) {
        LUG_LOG.error("GltfLoader::createTexture: Can't load the texture {}", asset.images[gltfTexture.source].uri);
        return nullptr;
    }

    // glTF defaults apply here only. Render targets and UI have separate policies.
    textureBuilder.setMagFilter(Render::Texture::Filter::Linear);
    textureBuilder.setMinFilter(Render::Texture::Filter::Linear);
    textureBuilder.setGenerateMipmaps(mipmapped);
    textureBuilder.setAlphaWeightedMipmaps(weighted);
    if (weighted) textureBuilder.setAlphaCoverageCutoff(cutoff);
    textureBuilder.setMipMapFilter(Render::Texture::Filter::Linear);
    textureBuilder.setWrapS(Render::Texture::WrappingMode::Repeat);
    textureBuilder.setWrapT(Render::Texture::WrappingMode::Repeat);
    if (gltfTexture.sampler != -1) {
        const gltf2::Sampler& sampler = asset.samplers[gltfTexture.sampler];
        switch(sampler.magFilter) {
            case gltf2::Sampler::MagFilter::None:
                break;
            case gltf2::Sampler::MagFilter::Nearest:
                textureBuilder.setMagFilter(Render::Texture::Filter::Nearest);
                break;
            case gltf2::Sampler::MagFilter::Linear:
                textureBuilder.setMagFilter(Render::Texture::Filter::Linear);
                break;
        }

        switch(sampler.minFilter) {
            case gltf2::Sampler::MinFilter::None:
                break;
            case gltf2::Sampler::MinFilter::Nearest:
                textureBuilder.setMinFilter(Render::Texture::Filter::Nearest);
                break;
            case gltf2::Sampler::MinFilter::Linear:
                textureBuilder.setMinFilter(Render::Texture::Filter::Linear);
                break;
            case gltf2::Sampler::MinFilter::NearestMipMapNearest:
                textureBuilder.setMinFilter(Render::Texture::Filter::Nearest);
                textureBuilder.setMipMapFilter(Render::Texture::Filter::Nearest);
                break;
            case gltf2::Sampler::MinFilter::LinearMipMapNearest:
                textureBuilder.setMinFilter(Render::Texture::Filter::Linear);
                textureBuilder.setMipMapFilter(Render::Texture::Filter::Nearest);
                break;
            case gltf2::Sampler::MinFilter::NearestMipMapLinear:
                textureBuilder.setMinFilter(Render::Texture::Filter::Nearest);
                textureBuilder.setMipMapFilter(Render::Texture::Filter::Linear);
                break;
            case gltf2::Sampler::MinFilter::LinearMipMapLinear:
                textureBuilder.setMinFilter(Render::Texture::Filter::Linear);
                textureBuilder.setMipMapFilter(Render::Texture::Filter::Linear);
                break;
        }

        switch(sampler.wrapS) {
            case gltf2::Sampler::WrappingMode::ClampToEdge:
                textureBuilder.setWrapS(Render::Texture::WrappingMode::ClampToEdge);
                break;
            case gltf2::Sampler::WrappingMode::MirroredRepeat:
                textureBuilder.setWrapS(Render::Texture::WrappingMode::MirroredRepeat);
                break;
            case gltf2::Sampler::WrappingMode::Repeat:
                textureBuilder.setWrapS(Render::Texture::WrappingMode::Repeat);
                break;
        }

        switch(sampler.wrapT) {
            case gltf2::Sampler::WrappingMode::ClampToEdge:
                textureBuilder.setWrapT(Render::Texture::WrappingMode::ClampToEdge);
                break;
            case gltf2::Sampler::WrappingMode::MirroredRepeat:
                textureBuilder.setWrapT(Render::Texture::WrappingMode::MirroredRepeat);
                break;
            case gltf2::Sampler::WrappingMode::Repeat:
                textureBuilder.setWrapT(Render::Texture::WrappingMode::Repeat);
                break;
        }
    }

    cached = textureBuilder.build();
    if (cached && weighted && cached->getWidth() == 1 && cached->getHeight() == 1) {
        // A 1x1 image never has a second level, even with a mipmapped sampler.
        variants.color = cached;
    }
    if (!cached) LUG_LOG.error("GltfLoader::createTexture: cannot build {}", asset.images[gltfTexture.source].uri);
    return cached;
}

Resource::SharedPtr<Render::Material> GltfLoader::createMaterial(Renderer& renderer, const gltf2::Asset& asset, GltfLoader::LoadedAssets& loadedAssets, int32_t index) {
    if (index == -1) {
        return createDefaultMaterial(renderer, loadedAssets);
    }

    if (loadedAssets.materials[index]) {
        return loadedAssets.materials[index];
    }

    const gltf2::Material& gltfMaterial = asset.materials[index];

    Builder::Material materialBuilder(renderer);

    materialBuilder.setName(gltfMaterial.name);
    materialBuilder.setDoubleSided(gltfMaterial.doubleSided);
    const bool masked = gltfMaterial.alphaMode == gltf2::Material::AlphaMode::Mask;
    if (masked) {
        materialBuilder.setAlphaCutoff(gltfMaterial.alphaCutoff);
    }

    materialBuilder.setBaseColorFactor({
        gltfMaterial.pbr.baseColorFactor[0],
        gltfMaterial.pbr.baseColorFactor[1],
        gltfMaterial.pbr.baseColorFactor[2],
        gltfMaterial.pbr.baseColorFactor[3]
    });

    if (gltfMaterial.pbr.baseColorTexture.index != -1) {
        const auto usage = masked && gltfMaterial.alphaCutoff > 0.0f ? TextureUsage::MaskedColor : TextureUsage::Color;
        // The fragment shader tests texture alpha multiplied by the base color factor.
        const float alpha = gltfMaterial.pbr.baseColorFactor[3];
        const float cutoff = usage == TextureUsage::MaskedColor && gltfMaterial.alphaCutoff < alpha
            ? gltfMaterial.alphaCutoff / alpha : 0.0f;
        auto texture = createTexture(renderer, asset, loadedAssets, gltfMaterial.pbr.baseColorTexture.index, usage, cutoff);
        if (!texture) {
            LUG_LOG.error("GltfLoader::createMaterial Can't create the texture resource");
            return nullptr;
        }

        materialBuilder.setBaseColorTexture(texture, gltfMaterial.pbr.baseColorTexture.texCoord);
    }

    materialBuilder.setMetallicFactor(gltfMaterial.pbr.metallicFactor);
    materialBuilder.setRoughnessFactor(gltfMaterial.pbr.roughnessFactor);

    if (gltfMaterial.pbr.metallicRoughnessTexture.index != -1) {
        Resource::SharedPtr<Render::Texture> texture = createTexture(renderer, asset, loadedAssets, gltfMaterial.pbr.metallicRoughnessTexture.index);
        if (!texture) {
            LUG_LOG.error("GltfLoader::createMaterial Can't create the texture resource");
            return nullptr;
        }

        materialBuilder.setMetallicRoughnessTexture(texture, gltfMaterial.pbr.metallicRoughnessTexture.texCoord);
    }

    if (gltfMaterial.normalTexture.index != -1) {
        Resource::SharedPtr<Render::Texture> texture = createTexture(renderer, asset, loadedAssets, gltfMaterial.normalTexture.index);
        if (!texture) {
            LUG_LOG.error("GltfLoader::createMaterial Can't create the texture resource");
            return nullptr;
        }

        materialBuilder.setNormalTexture(texture, gltfMaterial.normalTexture.texCoord, gltfMaterial.normalTexture.scale);
    }

    if (gltfMaterial.occlusionTexture.index != -1) {
        Resource::SharedPtr<Render::Texture> texture = createTexture(renderer, asset, loadedAssets, gltfMaterial.occlusionTexture.index);
        if (!texture) {
            LUG_LOG.error("GltfLoader::createMaterial Can't create the texture resource");
            return nullptr;
        }

        materialBuilder.setOcclusionTexture(texture, gltfMaterial.occlusionTexture.texCoord, gltfMaterial.occlusionTexture.strength);
    }

    if (gltfMaterial.emissiveTexture.index != -1) {
        Resource::SharedPtr<Render::Texture> texture = createTexture(renderer, asset, loadedAssets, gltfMaterial.emissiveTexture.index, TextureUsage::Color);
        if (!texture) {
            LUG_LOG.error("GltfLoader::createMaterial Can't create the texture resource");
            return nullptr;
        }

        materialBuilder.setEmissiveTexture(texture, gltfMaterial.emissiveTexture.texCoord);
    }

    materialBuilder.setEmissiveFactor({
        gltfMaterial.emissiveFactor[0],
        gltfMaterial.emissiveFactor[1],
        gltfMaterial.emissiveFactor[2]
    });

    loadedAssets.materials[index] = materialBuilder.build();
    return loadedAssets.materials[index];
}

Resource::SharedPtr<Render::Material> GltfLoader::createDefaultMaterial(Renderer& renderer, GltfLoader::LoadedAssets& loadedAssets) {
    if (loadedAssets.defaultMaterial) {
        return loadedAssets.defaultMaterial;
    }

    Builder::Material materialBuilder(renderer);

    loadedAssets.defaultMaterial = materialBuilder.build();
    return loadedAssets.defaultMaterial;
}

static void* generateNormals(float* positions, uint32_t accessorCount) {
    Math::Vec3f* data = new Math::Vec3f[accessorCount];

    uint32_t trianglesCount = accessorCount / 3;
    uint32_t positionsIdx = 0;
    for (uint32_t i = 0; i < trianglesCount; ++i) {
        Math::Vec3f a{positions[positionsIdx], positions[positionsIdx + 1], positions[positionsIdx + 2]};
        Math::Vec3f b{positions[positionsIdx + 3], positions[positionsIdx + 4], positions[positionsIdx + 5]};
        Math::Vec3f c{positions[positionsIdx + 6], positions[positionsIdx + 7], positions[positionsIdx + 8]};
        Math::Vec3f edge1 = b - a;
        Math::Vec3f edge2 = c - a;

        data[i++] = cross(edge1, edge2);
    }

    return data;
}

Resource::SharedPtr<Render::Mesh> GltfLoader::createMesh(Renderer& renderer, const gltf2::Asset& asset, GltfLoader::LoadedAssets& loadedAssets, int32_t index) {
    const gltf2::Mesh& gltfMesh = asset.meshes[index];

    if (loadedAssets.meshes[index]) {
        return loadedAssets.meshes[index];
    }

    Builder::Mesh meshBuilder(renderer);
    meshBuilder.setName(gltfMesh.name);

    for (const gltf2::Primitive& gltfPrimitive : gltfMesh.primitives) {
        Builder::Mesh::PrimitiveSet* primitiveSet = meshBuilder.addPrimitiveSet();

        // Mode
        switch (gltfPrimitive.mode) {
            case gltf2::Primitive::Mode::Points:
                primitiveSet->setMode(Render::Mesh::PrimitiveSet::Mode::Points);
                break;
            case gltf2::Primitive::Mode::Lines:
                primitiveSet->setMode(Render::Mesh::PrimitiveSet::Mode::Lines);
                break;
            case gltf2::Primitive::Mode::LineLoop:
                LUG_LOG.error("GltfLoader::createMesh Unsupported mode LineLoop");
                return nullptr;
            case gltf2::Primitive::Mode::LineStrip:
                primitiveSet->setMode(Render::Mesh::PrimitiveSet::Mode::LineStrip);
                break;
            case gltf2::Primitive::Mode::Triangles:
                primitiveSet->setMode(Render::Mesh::PrimitiveSet::Mode::Triangles);
                break;
            case gltf2::Primitive::Mode::TriangleStrip:
                primitiveSet->setMode(Render::Mesh::PrimitiveSet::Mode::TriangleStrip);
                break;
            case gltf2::Primitive::Mode::TriangleFan:
                primitiveSet->setMode(Render::Mesh::PrimitiveSet::Mode::TriangleFan);
                break;
        }

        // Reuse temporary storage only for interleaved data. addAttributeBuffer copies it.
        std::vector<char> packed;
        if (gltfPrimitive.indices != -1) {
            if (static_cast<size_t>(gltfPrimitive.indices) >= asset.accessors.size()) {
                LUG_LOG.error("GltfLoader::createMesh Invalid index accessor");
                return nullptr;
            }
            const auto& accessor = asset.accessors[gltfPrimitive.indices];
            const uint32_t componentSize = getAttributeSize(accessor);
            const auto* data = getBufferViewData(asset, accessor, componentSize, packed);
            if (!data) {
                return nullptr;
            }
            primitiveSet->addAttributeBuffer(
                data,
                componentSize,
                accessor.count,
                Render::Mesh::PrimitiveSet::Attribute::Type::Indice
            );
        }

        // Attributes
        struct {
            void* data{nullptr};
            uint32_t accessorCount{0};
        } positions; // Store positions for normals generation
        bool hasNormals = false;

        for (auto& attribute : gltfPrimitive.attributes) {
            Render::Mesh::PrimitiveSet::Attribute::Type type;
            if (attribute.first == "POSITION") {
                type = Render::Mesh::PrimitiveSet::Attribute::Type::Position;
            } else if (attribute.first == "NORMAL") {
                type = Render::Mesh::PrimitiveSet::Attribute::Type::Normal;
                hasNormals = true;
            } else if (attribute.first == "TANGENT") {
                type = Render::Mesh::PrimitiveSet::Attribute::Type::Tangent;
            } else if (attribute.first.find("TEXCOORD_") != std::string::npos) {
                type = Render::Mesh::PrimitiveSet::Attribute::Type::TexCoord;
            } else if (attribute.first.find("COLOR_") != std::string::npos) {
                type = Render::Mesh::PrimitiveSet::Attribute::Type::Color;
            } else {
                LUG_LOG.warn("GltfLoader::createMesh Unsupported attribute {}", attribute.first);
                continue;
            }

            if (static_cast<size_t>(attribute.second) >= asset.accessors.size()) {
                LUG_LOG.error("GltfLoader::createMesh Invalid attribute accessor");
                return nullptr;
            }
            const auto& accessor = asset.accessors[attribute.second];
            const bool isPosition = type == Render::Mesh::PrimitiveSet::Attribute::Type::Position;
            if (isPosition) {
                if (accessor.type != gltf2::Accessor::Type::Vec3 || accessor.componentType != gltf2::Accessor::ComponentType::Float) {
                    LUG_LOG.error("GltfLoader::createMesh Expected FLOAT VEC3 positions");
                    return nullptr;
                }
                primitiveSet->setLocalBounds(getPositionBounds(accessor));
            }

            const uint32_t elementSize = getAttributeSize(accessor);
            const auto* data = getBufferViewData(asset, accessor, elementSize, packed);
            if (!data) {
                return nullptr;
            }
            primitiveSet->addAttributeBuffer(data, elementSize, accessor.count, type);
            if (isPosition) {
                // Use the builder's stable copy even when the next attribute reuses packed.
                positions.data = primitiveSet->getAttributes().back().buffer.data;
                positions.accessorCount = accessor.count;
            }
        }

        // Generate flat normals if there is not any
        if (!hasNormals) {
            void* data = generateNormals((float*)positions.data, positions.accessorCount);
            if (!data) {
                return nullptr;
            }
            primitiveSet->addAttributeBuffer(
                data, sizeof(Math::Vec3f), positions.accessorCount,
                Render::Mesh::PrimitiveSet::Attribute::Type::Normal
            );
        }

        // Material
        Resource::SharedPtr<Render::Material> material = createMaterial(renderer, asset, loadedAssets, gltfPrimitive.material);
        if (!material) {
            LUG_LOG.error("GltfLoader::createMesh Can't create the material resource");
            return nullptr;
        }

        primitiveSet->setMaterial(material);

        // TODO(nokitoo): set node transformations
    }

    loadedAssets.meshes[index] = meshBuilder.build();
    return loadedAssets.meshes[index];
}

bool GltfLoader::createNode(Renderer& renderer, const gltf2::Asset& asset, GltfLoader::LoadedAssets& loadedAssets, int32_t index, Scene::Node& parent) {
    const gltf2::Node& gltfNode = asset.nodes[index];

    Scene::Node* node = parent.createSceneNode(gltfNode.name);
    parent.attachChild(*node);

    if (gltfNode.mesh != -1) {
        Resource::SharedPtr<Render::Mesh> mesh = createMesh(renderer, asset, loadedAssets, gltfNode.mesh);
        if (!mesh) {
            LUG_LOG.error("GltfLoader::createNode Can't create the mesh resource");
            return false;
        }
        node->attachMeshInstance(mesh);
    }

    node->setPosition({
        gltfNode.translation[0],
        gltfNode.translation[1],
        gltfNode.translation[2]
    }, Node::TransformSpace::Parent);

    node->setRotation(Math::Quatf{
        gltfNode.rotation[3],
        gltfNode.rotation[0],
        gltfNode.rotation[1],
        gltfNode.rotation[2]
    }, Node::TransformSpace::Parent);

    node->scale({
        gltfNode.scale[0],
        gltfNode.scale[1],
        gltfNode.scale[2]
    });

    for (uint32_t nodeIdx : gltfNode.children) {
        if (!createNode(renderer, asset, loadedAssets, nodeIdx, *node)) {
            return false;
        }
    }

    return true;
}

Resource::SharedPtr<Resource> GltfLoader::loadFile(const std::string& filename) {
    gltf2::Asset asset;
    try {
        asset = gltf2::load(filename);
        // TODO(nokitoo): Format the asset if not already done
        // Should we store the version of format in asset.extensions or asset.copyright/asset.version ?
    } catch (gltf2::MisformattedException& e) {
        LUG_LOG.error("GltfLoader::loadFile Can't load the file \"{}\": {}", filename, e.what());
        return nullptr;
    }

    // Create the container for the already loaded assets
    GltfLoader::LoadedAssets loadedAssets;

    loadedAssets.textures.resize(asset.textures.size());
    loadedAssets.materials.resize(asset.materials.size());
    loadedAssets.meshes.resize(asset.meshes.size());

    // Load the scene
    if (asset.scene == -1) { // No scene to load
        return nullptr;
    }
    const gltf2::Scene& gltfScene = asset.scenes[asset.scene];

    Builder::Scene sceneBuilder(_renderer);
    sceneBuilder.setName(gltfScene.name);

    Resource::SharedPtr<lug::Graphics::Scene::Scene> scene = sceneBuilder.build();
    if (!scene) {
        LUG_LOG.error("GltfLoader::loadFile Can't create the scene resource");
        return nullptr;
    }

    for (uint32_t nodeIdx : gltfScene.nodes) {
        if (!createNode(_renderer, asset, loadedAssets, nodeIdx, scene->getRoot())) {
            return nullptr;
        }
    }

    return Resource::SharedPtr<Resource>::cast(scene);
}

} // Graphics
} // lug
