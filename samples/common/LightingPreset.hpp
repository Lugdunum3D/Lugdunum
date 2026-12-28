#pragma once

#include <lug/Graphics/Render/SkyBox.hpp>
#include <lug/Graphics/Scene/Scene.hpp>

namespace lighting {

struct Preset {
    const char* name;
    const char* environment;
    const char* background;
    float ambient;
    float directional;
    lug::Math::Vec3f direction;
};

extern const Preset legacyHello;
extern const Preset monument;
extern const Preset workshop;
extern const Preset garage;
extern const Preset garageDirectional;

// Hello initializes the whole scene. Materials caches just the maps per panorama.
class Lighting {
public:
    bool init(lug::Graphics::Renderer& renderer, lug::Graphics::Scene::Scene& scene, const Preset& preset);
    bool loadEnvironment(lug::Graphics::Renderer& renderer, const char* environment, const char* background = nullptr);
    void apply(lug::Graphics::Render::Material& material, bool diffuse = true, bool specular = true) const;
    void apply(const lug::Graphics::Scene::Node& node) const;

private:
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::SkyBox> _sky;
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::SkyBox> _irradiance;
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::SkyBox> _prefiltered;
};

} // namespace lighting
