#include "LightingPreset.hpp"
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/SkyBox.hpp>
#include <lug/Graphics/Renderer.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lighting {
using namespace lug::Graphics;

constexpr char desert[] = "textures/Road_to_MonumentValley/Environnement.hdr";
constexpr char desertBackground[] = "textures/Road_to_MonumentValley/Background.jpg";
constexpr char studio[] = "lighting/artist_workshop_2k.hdr";
constexpr char parking[] = "lighting/garage.hdr";

const Preset legacyHello{"Legacy", desert, desertBackground, 0.01f, 2.f, {-5.f, -5.f, -5.f}};
const Preset monument{"Monument Valley", desert, desertBackground, 0.f, 0.f, {}};
const Preset workshop{"Artist Workshop", studio, studio, 0.f, 0.f, {}};
const Preset garage{"Garage", parking, parking, 0.f, 0.f, {}};
const Preset garageDirectional{"Garage + directional", parking, parking, 0.f, 1.f, {-2.f, -2.f, -1.f}};

bool Lighting::init(Renderer& renderer, Scene::Scene& scene, const Preset& preset) {
    // Forward currently submits geometry only for nonempty light batches.
    // A black ambient light keeps IBL-only views drawable without adding energy.
    if (preset.ambient > 0.f || preset.directional == 0.f) {
        Builder::Light builder{renderer};
        builder.setType(Render::Light::Type::Ambient);
        builder.setColor({preset.ambient, preset.ambient, preset.ambient, 1.f});
        auto light = builder.build();
        if (!light) {
            return false;
        }
        scene.getRoot().attachLight(light);
    }
    if (preset.directional > 0.f) {
        Builder::Light builder{renderer};
        builder.setType(Render::Light::Type::Directional);
        builder.setColor({preset.directional, preset.directional, preset.directional, 1.f});
        builder.setDirection(preset.direction);
        auto light = builder.build();
        if (!light) {
            return false;
        }
        auto* node = scene.createSceneNode("light");
        scene.getRoot().attachChild(*node);
        node->attachLight(light);
    }

    if (!loadEnvironment(renderer, preset.environment, preset.background)) {
        return false;
    }
    if (preset.background) {
        scene.setSkyBox(_sky);
    }
    return true;
}

bool Lighting::loadEnvironment(Renderer& renderer, const char* environment, const char* background) {
    Builder::SkyBox builder{renderer};
    builder.setMagFilter(Render::Texture::Filter::Linear);
    builder.setMinFilter(Render::Texture::Filter::Linear);
    // Calibration scenes keep their clear color across all environments.
    if (background) {
        builder.setBackgroundFilename(background);
    }
    builder.setEnvironnementFilename(environment);
    auto sky = builder.build();
    if (!sky) {
        LUG_LOG.error("Cannot load lighting from {}", environment);
        return false;
    }
    auto irradiance = sky->createIrradianceMap(renderer);
    auto prefiltered = sky->createPrefilteredMap(renderer);
    if (!irradiance || !prefiltered) {
        LUG_LOG.error("Cannot create lighting maps for {}", environment);
        return false;
    }
    _sky = sky;
    _irradiance = irradiance;
    _prefiltered = prefiltered;
    return true;
}

void Lighting::apply(Render::Material& material, bool diffuse, bool specular) const {
    // Changing only the direct light must not dirty the material buffers.
    const auto irradiance = diffuse ? _irradiance : nullptr;
    const auto prefiltered = specular ? _prefiltered : nullptr;
    if (material.getIrradianceMap().get() != irradiance.get()) {
        material.setIrradianceMap(irradiance);
    }
    if (material.getPrefilteredMap().get() != prefiltered.get()) {
        material.setPrefilteredMap(prefiltered);
    }
}

void Lighting::apply(const Scene::Node& node) const {
    if (const auto* instance = node.getMeshInstance()) {
        for (const auto& material : instance->materials) {
            apply(*material);
        }
    }
    for (const auto* child : node.getChildren()) {
        apply(*static_cast<const Scene::Node*>(child));
    }
}

} // namespace lighting
