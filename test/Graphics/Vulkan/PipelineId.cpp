#include <gtest/gtest.h>
#include <map>
#include <unordered_map>

#include <lug/Graphics/Vulkan/Render/Pipeline.hpp>

namespace {
using Pipeline = lug::Graphics::Vulkan::Render::Pipeline;
using Id = Pipeline::Id;

TEST(PipelineId, PreservesAllBitsInBatchesAndCache) {
    EXPECT_FALSE(static_cast<bool>(Id{}));
    const Id base = Pipeline::getModelBaseId();
    std::map<Id, unsigned> batches{{base, 0}};
    std::unordered_map<Id, unsigned> cache{{base, 0}};
    for (unsigned bit = 32; bit < 64; ++bit) {
        const uint64_t flag = uint64_t{1} << bit;
        const uint64_t value = base.value | flag;
        const Id id{value};
        EXPECT_TRUE(static_cast<bool>(Id{flag}));
        EXPECT_EQ(static_cast<uint64_t>(id), value);
        EXPECT_NE(id, base);
        EXPECT_TRUE(base < id);
        EXPECT_EQ(std::hash<Id>{}(id), std::hash<uint64_t>{}(value));
        const Id forwardPlus = id.withForwardPlus();
        EXPECT_EQ(forwardPlus.getType(), Pipeline::Type::ModelForwardPlus);
        EXPECT_EQ(forwardPlus.value, base.withForwardPlus().value | flag);
        EXPECT_TRUE(batches.emplace(id, bit).second);
        EXPECT_TRUE(cache.emplace(id, bit).second);
    }
    for (const auto& entry : batches) {
        EXPECT_EQ(cache.at(entry.first), entry.second);
    }
}

TEST(PipelineId, AlphaToCoverageUsesBit32InBothForwardPaths) {
    const Id base = Pipeline::getModelBaseId();
    auto extra = base.getModelExtraPart();
    extra.antialiasing = 2;
    const auto msaa = Id::createModel(base.getModelPrimitivePart(), base.getModelMaterialPart(), extra);
    extra.alphaToCoverage = 1;
    const auto covered = Id::createModel(base.getModelPrimitivePart(), base.getModelMaterialPart(), extra);
    EXPECT_EQ(covered.value ^ msaa.value, uint64_t{1} << 32);
    EXPECT_TRUE(covered.getModelExtraPart().alphaToCoverage);
    EXPECT_EQ(covered.withForwardPlus().value ^ msaa.withForwardPlus().value, uint64_t{1} << 32);
}

TEST(PipelineId, PacksOnlyNamedFieldsAndKeepsExistingLayout) {
    Id::Model::PrimitivePart primitive{};
    Id::Model::MaterialPart material{};
    Id::Model::ExtraPart extra{};
    primitive.positionVertexData = 1;
    primitive.primitiveMode = 4;
    material.normalInfo = 2;
    material.doubleSided = 1;
    extra.antialiasing = 2;
    extra.prefilteredMapInfo = 1;
    const auto model = Id::createModel(primitive, material, extra);
    // Keep the previous low word, including its highest bit. No spare bits
    // from the compact inputs may leak into the upper word.
    EXPECT_EQ(model.value, 0x90841008ULL);
    EXPECT_EQ(static_cast<uint32_t>(model.getModelPrimitivePart()), primitive.value);
    EXPECT_EQ(static_cast<uint32_t>(model.getModelMaterialPart()), material.value);
    EXPECT_EQ(static_cast<uint32_t>(model.getModelExtraPart()), extra.value);
    EXPECT_EQ(Id::createModel(model.getModelPrimitivePart(), model.getModelMaterialPart(), model.getModelExtraPart()), model);
    primitive.value |= 0x80000000u;
    material.value |= 0x80000000u;
    extra.value |= 0x80000000u;
    EXPECT_EQ(Id::createModel(primitive, material, extra), model);

    Id::Skybox::ExtraPart sky{};
    sky.antialiasing = 2;
    const auto skybox = Id::createSkybox(sky);
    EXPECT_EQ(skybox.value, 0x11ULL);
    EXPECT_EQ(static_cast<uint32_t>(skybox.getSkyboxExtraPart()), sky.value);
    EXPECT_EQ(Id::createSkybox(skybox.getSkyboxExtraPart()), skybox);
    sky.value |= 0x80000000u;
    EXPECT_EQ(Id::createSkybox(sky), skybox);
    EXPECT_EQ(Id::createIrradianceMap().value, 2u);
    EXPECT_EQ(Id::createPrefilteredMap().value, 3u);
    EXPECT_EQ(Id::createBrdfLut().value, 4u);
}
} // namespace
