#include <fstream>
#include <iostream>
#include <stdexcept>

#include <lug/Graphics/Builder/SkyBox.hpp>
#include <lug/Graphics/Graphics.hpp>
#include <lug/Graphics/ResourceManager.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>

namespace {

using lug::Graphics::Vulkan::Renderer;
using lug::Graphics::Vulkan::API::DeviceMemory;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

auto load(Renderer& renderer, const char* filename) {
    lug::Graphics::Builder::SkyBox builder{renderer};
    builder.setEnvironnementFilename(filename);
    return builder.build();
}

void checkEnvironments(Renderer& renderer) {
    constexpr char invalid[] = "invalid-skybox.hdr";
    CHECK(std::ifstream(invalid).good());
    CHECK(!renderer.getSkyBoxMesh() && !renderer.getBrdfLut());
    const auto* resources = renderer.getResourceManager();
    const auto initial = resources->getStats();
    CHECK(!load(renderer, invalid));
    CHECK(!renderer.getSkyBoxMesh() && !renderer.getBrdfLut());
    CHECK(resources->getStats().total == initial.total);

    auto monument = load(renderer, "monument-skybox.hdr");
    const auto* mesh = renderer.getSkyBoxMesh();
    const auto* lut = renderer.getBrdfLut();
    CHECK(monument && mesh && lut);
    CHECK(monument->createIrradianceMap(renderer));
    CHECK(monument->createPrefilteredMap(renderer));
    CHECK(!load(renderer, invalid));
    CHECK(renderer.getSkyBoxMesh() == mesh && renderer.getBrdfLut() == lut);

    const auto before = resources->getStats();
    auto tiny = load(renderer, "tiny-skybox.hdr");
    CHECK(tiny && tiny->getEnvironnementTexture().get() != monument->getEnvironnementTexture().get());
    CHECK(tiny->getEnvironnementTexture()->getWidth() == 1 && tiny->getEnvironnementTexture()->getHeight() == 1);
    CHECK(tiny->createIrradianceMap(renderer));
    CHECK(tiny->createPrefilteredMap(renderer));
    CHECK(renderer.getSkyBoxMesh() == mesh && renderer.getBrdfLut() == lut);
    // Only the environment and its two derived maps, each with a texture and a skybox.
    const auto after = resources->getStats();
    CHECK(after.skyBoxes == before.skyBoxes + 3 && after.textures == before.textures + 3);
    CHECK(after.total == before.total + 6);
    std::cout << "PASS failed loads, retry and shared mesh/LUT across two environments\n";
}

void checkRenderer(const char* shadersRoot, bool recreate) {
    lug::Graphics::Graphics graphics{"SkyBoxLifetime", {1, 0, 0}};
    lug::Graphics::Graphics::InitInfo info{};
    info.rendererType = lug::Graphics::Renderer::Type::Vulkan;
    info.rendererInitInfo.shadersRoot = shadersRoot;
    info.mandatoryModules = {lug::Graphics::Module::Type::Core};
    CHECK(graphics.init(info));
    auto& renderer = static_cast<Renderer&>(*graphics.getRenderer());
    checkEnvironments(renderer);
    if (recreate) {
        CHECK(graphics.finishInit());
        checkEnvironments(renderer);
        std::cout << "PASS device recreation on the same renderer\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        CHECK(argc == 2);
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
