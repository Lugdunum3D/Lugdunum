#include <fstream>
#include <iostream>
#include <stdexcept>

#include <lug/Graphics/Builder/SkyBox.hpp>
#include <lug/Graphics/Graphics.hpp>
#include <lug/Graphics/ResourceManager.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace {

using lug::Graphics::Vulkan::Renderer;
using lug::Graphics::Vulkan::API::DeviceMemory;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

auto load(Renderer& renderer, const char* filename) {
    lug::Graphics::Builder::SkyBox builder{renderer};
    builder.setEnvironnementFilename(filename);
    return builder.build();
}

void checkEnvironments(Renderer& renderer, const char* invalid) {
    CHECK(!renderer.getSkyBoxMesh() && !renderer.getBrdfLut());
    const auto* resources = renderer.getResourceManager();
    const auto initial = resources->getStats();
    CHECK(!load(renderer, invalid));
    CHECK(!renderer.getSkyBoxMesh() && !renderer.getBrdfLut());
    CHECK(resources->getStats().total == initial.total);

    auto workshop = load(renderer, "lighting/artist_workshop_2k.hdr");
    const auto* mesh = renderer.getSkyBoxMesh();
    const auto* lut = renderer.getBrdfLut();
    CHECK(workshop && mesh && lut);
    CHECK(workshop->createIrradianceMap(renderer));
    CHECK(workshop->createPrefilteredMap(renderer));
    CHECK(!load(renderer, invalid));
    CHECK(renderer.getSkyBoxMesh() == mesh && renderer.getBrdfLut() == lut);

    const auto before = resources->getStats();
    auto garage = load(renderer, "lighting/garage.hdr");
    CHECK(garage && garage->getEnvironnementTexture().get() != workshop->getEnvironnementTexture().get());
    CHECK(garage->createIrradianceMap(renderer));
    CHECK(garage->createPrefilteredMap(renderer));
    CHECK(renderer.getSkyBoxMesh() == mesh && renderer.getBrdfLut() == lut);
    // Only the environment and its two derived maps, each with a texture and a skybox.
    const auto after = resources->getStats();
    CHECK(after.skyBoxes == before.skyBoxes + 3 && after.textures == before.textures + 3);
    CHECK(after.total == before.total + 6);
    std::cout << "PASS failed loads, retry and shared mesh/LUT across two environments\n";
}

void checkRenderer(const char* invalid, bool recreate) {
    lug::Graphics::Graphics graphics{"SkyBoxLifetime", {1, 0, 0}};
    lug::Graphics::Graphics::InitInfo info{};
    info.rendererType = lug::Graphics::Renderer::Type::Vulkan;
    info.rendererInitInfo.shadersRoot = "shaders/";
    info.mandatoryModules = {lug::Graphics::Module::Type::Core};
    CHECK(graphics.init(info));
    auto& renderer = static_cast<Renderer&>(*graphics.getRenderer());
    checkEnvironments(renderer, invalid);
    if (recreate) {
        CHECK(graphics.finishInit());
        checkEnvironments(renderer, invalid);
        std::cout << "PASS device recreation on the same renderer\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 2 && std::ifstream(argv[1]).good());
        for (bool recreate : {true, false}) {
            checkRenderer(argv[1], recreate);
            const auto stats = DeviceMemory::getStats();
            CHECK(stats.live == 0 && stats.bytes == 0);
            std::cout << "PASS renderer shutdown, zero live Vulkan allocations\n";
        }
    } catch (const std::exception& error) {
        std::cerr << "SkyBoxLifetime failed at " << error.what() << '\n';
        return 1;
    }
    return 0;
}
