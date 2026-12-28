#pragma once

#include "LightingPreset.hpp"
#include <cmath>
#include <string>
#include <lug/Math/Geometry/BoundingBox.hpp>
#include <lug/Math/Geometry/Trigonometry.hpp>

namespace hello {

constexpr float fovY = 45.f;

struct Pose {
    lug::Math::Vec3f eye{5.f, 0.f, 0.f};
    lug::Math::Vec3f target{0.f, 0.f, 0.f};
};

struct Reference {
    std::string name;
    std::string view{"front"};
    bool noMsaa{false};

    bool enabled() const { return !name.empty(); }
    bool presentation() const { return name == "pex"; }
    bool khronos() const { return name == "khronos" || presentation(); }

    bool parse(int argc, const char* const argv[]) {
        bool hasView = false;
        for (int i = 1; i < argc; ++i) {
            const std::string arg{argv[i]};
            if (arg.find("--reference=") == 0 && !enabled()) {
                name = arg.substr(12);
                if (name != "legacy" && name != "monument" && name != "workshop" && !khronos()) {
                    return false;
                }
            } else if (arg.find("--view=") == 0 && !hasView) {
                hasView = true;
                view = arg.substr(7);
                if (view != "front" && view != "three-quarter" && view != "visor") {
                    return false;
                }
            } else if (arg == "--no-msaa" && !noMsaa) {
                noMsaa = true;
            } else {
                return false;
            }
        }
        return enabled() || argc == 1;
    }

    lighting::Preset lightingPreset() const {
        if (!enabled() || name == "legacy") {
            return lighting::legacyHello;
        }
        if (name == "monument") {
            return lighting::monument;
        }
        auto preset = lighting::workshop;
        if (presentation()) {
            preset.background = "lighting/workshop-soft.ppm";
        }
        return preset;
    }

    bool frame(const lug::Math::Geometry::BoundingBoxf& bounds, Pose& pose) const {
        const float radius = bounds.getHalfExtent().length();
        if (!bounds.isValid() || !std::isfinite(radius) || radius <= 0.f) {
            return false;
        }
        pose.target = bounds.getCenter();
        // PEX glTF viewer's initial camera distance, in world units.
        const float distance = 2.f * radius / std::tan(lug::Math::Geometry::radians(fovY * 0.5f));
        if (view == "visor") {
            pose.target.y() += 0.08f * radius;
            pose.eye = pose.target + lug::Math::Vec3f{0.f, 0.f, -1.5f * radius};
        } else if (view == "three-quarter") {
            pose.target.y() -= 0.075f * radius;
            pose.eye = pose.target + lug::Math::normalize(lug::Math::Vec3f{0.65f, 0.10f, -1.f}) * (2.f * radius);
        } else {
            pose.eye = pose.target + lug::Math::Vec3f{0.f, 0.f, -distance};
        }
        return true;
    }
};

} // namespace hello
