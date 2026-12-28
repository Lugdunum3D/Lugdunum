#pragma once

#include "LightingPreset.hpp"
#include <array>
#include <string>

namespace materials {

// The four uniform spheres share the mesh and camera of the textured sphere.
enum class Subject { Chrome, Satin, Grey, Blue, Grid, Iron };

struct Calibration {
    const char* key;
    const char* label;
    lug::Math::Vec4f color;
    float metallic;
    float roughness;
};

const std::array<Calibration, 4> calibration{{
    {"chrome", "Polished chrome", {1.f, 1.f, 1.f, 1.f}, 1.f, 0.f},
    {"satin", "Satin chrome", {1.f, 1.f, 1.f, 1.f}, 1.f, 0.3f},
    {"grey", "Neutral grey (18%)", {0.18f, 0.18f, 0.18f, 1.f}, 0.f, 1.f},
    {"blue", "PEX blue plastic", {0.1f, 0.5f, 0.8f, 1.f}, 0.f, 0.5f}
}};

inline const char* key(Subject subject) {
    if (subject == Subject::Grid) return "grid";
    if (subject == Subject::Iron) return "iron";
    return calibration[static_cast<size_t>(subject)].key;
}

inline const char* label(Subject subject) {
    if (subject == Subject::Grid) return "Material grid";
    if (subject == Subject::Iron) return "Rusted iron";
    return calibration[static_cast<size_t>(subject)].label;
}

constexpr Subject subjects[] = {
    Subject::Grid, Subject::Chrome, Subject::Satin, Subject::Grey, Subject::Blue, Subject::Iron
};

struct Rig {
    const char* key;
    const char* label;
    const lighting::Preset* preset;
    float yaw;

    // Keep the view, mesh and light together. PEX uses atan(x, -z) for
    // longitude, Lugdunum uses atan(z, x). Workshop also matches Hello's yaw.
    lug::Math::Vec3f world(const lug::Math::Vec3f& v) const {
        if (yaw == -90.f) return {-v.z(), v.y(), v.x()};
        if (yaw == 180.f) return {-v.x(), v.y(), -v.z()};
        return v;
    }

    lug::Math::Vec3f local(const lug::Math::Vec3f& v) const {
        if (yaw == -90.f) return {v.z(), v.y(), -v.x()};
        return world(v); // The other rotations are their own inverse.
    }
};

constexpr Rig rigs[] = {
    {"classic", "Classic / 4 point lights", nullptr, 0.f},
    {"workshop", "Artist Workshop / IBL", &lighting::workshop, 180.f},
    {"garage", "Garage / IBL", &lighting::garage, -90.f},
    {"garage-pex", "Garage PEX / IBL + sun", &lighting::garageDirectional, -90.f}
};

struct LightingSettings {
    explicit LightingSettings(const Rig& source = rigs[0])
        : rig(source), diffuse(source.preset != nullptr), specular(diffuse),
          directional(source.preset && source.preset->directional > 0.f) {}

    Rig rig;
    bool diffuse;
    bool specular;
    bool directional;
};

struct Options {
    Rig rig{rigs[0]};
    Subject subject{Subject::Grid};
    bool msaa{false};

    bool parse(int argc, const char* const argv[]) {
        bool hasSubject = false, hasLighting = false;
        for (int i = 1; i < argc; ++i) {
            const std::string arg{argv[i]};
            if (arg == "--msaa4x" && !msaa) {
                msaa = true;
            } else if (arg.find("--lighting=") == 0 && !hasLighting) {
                for (const auto& candidate : rigs) {
                    if (arg.substr(11) == candidate.key) {
                        rig = candidate;
                        hasLighting = true;
                        break;
                    }
                }
                if (!hasLighting) return false;
            } else if ((arg.find("--subject=") == 0 || arg == "--textured") && !hasSubject) {
                const std::string value = arg == "--textured" ? "iron" : arg.substr(10);
                for (auto candidate : subjects) {
                    if (value == key(candidate)) {
                        subject = candidate;
                        hasSubject = true;
                        break;
                    }
                }
                if (!hasSubject) return false;
            } else {
                return false;
            }
        }
        return true;
    }
};

} // namespace materials
