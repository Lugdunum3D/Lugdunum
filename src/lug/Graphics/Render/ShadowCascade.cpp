#include <lug/Graphics/Render/ShadowCascade.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <lug/Graphics/Render/RenderScene.hpp>
#include <lug/Math/Geometry/Transform.hpp>

namespace lug {
namespace Graphics {
namespace Render {

ShadowCascade ShadowCascade::fit(const Math::Mat4x4f& cameraToWorld, const Math::Mat4x4f& cameraProjection,
                                 float splitNear, float splitFar, const Math::Vec3f& lightDirection) {
    const float length = lightDirection.length();
    const float projectionDet = cameraProjection.det();
    const float worldDet = cameraToWorld.det();
    if (!(splitNear >= 0.f && splitNear < splitFar) || !std::isfinite(splitFar) ||
        length == 0.f || !std::isfinite(length) || projectionDet == 0.f || !std::isfinite(projectionDet) ||
        worldDet == 0.f || !std::isfinite(worldDet)) {
        return {};
    }

    // Orient the light axes independently of the camera. A vertical sun needs a different up vector.
    const Math::Vec3f direction = lightDirection / length;
    const Math::Vec3f up = std::abs(direction.y()) > 0.99f ? Math::Vec3f{0, 0, 1} : Math::Vec3f{0, 1, 0};
    ShadowCascade result;
    result.view = Math::Geometry::lookAt<float>({0, 0, 0}, direction, up);
    const auto cameraToLight = result.view * cameraToWorld;
    const auto inverseProjection = cameraProjection.inverse();

    // Unproject the four edges at Vulkan depths 0 and 1. Interpolate in camera space,
    // where depth is linear for both perspective and orthographic cameras.
    Math::Geometry::BoundingBoxf bounds;
    for (float x : {-1.f, 1.f}) {
        for (float y : {-1.f, 1.f}) {
            const auto a = inverseProjection * Math::Vec4f{x, y, 0, 1};
            const auto b = inverseProjection * Math::Vec4f{x, y, 1, 1};
            if (!(a.w() > 0.f && b.w() > 0.f)) {
                return {};
            }
            const Math::Vec3f nearPoint = Math::Vec3f(a) / a.w();
            const Math::Vec3f farPoint = Math::Vec3f(b) / b.w();
            const float depth = nearPoint.z() - farPoint.z();
            if (!(depth > 0.f)) {
                return {};
            }
            for (float distance : {splitNear, splitFar}) {
                const float t = (distance + nearPoint.z()) / depth;
                const Math::Vec3f point = nearPoint + (farPoint - nearPoint) * t;
                const auto lightPoint = cameraToLight * point;
                if (!std::isfinite(lightPoint.x()) || !std::isfinite(lightPoint.y()) || !std::isfinite(lightPoint.z())) {
                    return {};
                }
                bounds.expand(lightPoint);
            }
        }
    }

    const auto& lo = bounds.getMin();
    const auto& hi = bounds.getMax();
    if (lo.x() >= hi.x() || lo.y() >= hi.y() || lo.z() >= hi.z()) {
        return {};
    }

    // Keep boundary points inside after float rounding. Light-space forward is -Z.
    const float margin = 16.f * std::numeric_limits<float>::epsilon() *
                         (std::max)({1.f, lo.length(), hi.length()});
    result.view(2, 3) = -hi.z() - margin;
    result.receiverBounds = {{lo.x() - margin, lo.y() - margin, -(hi.z() - lo.z() + 2.f * margin)},
                             {hi.x() + margin, hi.y() + margin, 0.f}};
    result.updateProjection(0.f);
    if (!result.isValid()) {
        return {};
    }
    result.splitNear = splitNear;
    result.splitFar = splitFar;
    return result;
}

void ShadowCascade::selectCasters(const RenderScene& scene) {
    casterBounds = {};
    auto& indices = casters.primitiveIndices;
    auto& stats = casters.stats;
    indices.clear();
    stats = {};
    if (!isValid()) {
        return;
    }

    const auto& lo = receiverBounds.getMin();
    const auto& hi = receiverBounds.getMax();
    const auto& primitives = scene.getPrimitives();
    indices.reserve(primitives.size());
    for (std::size_t i = 0; i < primitives.size(); ++i) {
        const auto& primitive = primitives[i];
        if (!primitive.castShadows) {
            continue;
        }
        ++stats.candidatePrimitiveSets;
        stats.candidateTriangles += primitive.triangleCount;

        const auto box = primitive.worldBounds.transformed(view);
        if (!box.isValid()) {
            ++stats.invalidBounds;
            indices.push_back(i);
            continue;
        }

        // Rays travel along -Z. A caster can lie arbitrarily far towards the sun (+Z).
        // Reject only lateral misses and boxes entirely downstream of every receiver.
        const auto& minPoint = box.getMin();
        const auto& maxPoint = box.getMax();
        if (maxPoint.x() < lo.x() || minPoint.x() > hi.x() ||
            maxPoint.y() < lo.y() || minPoint.y() > hi.y() || maxPoint.z() < lo.z()) {
            ++stats.culledPrimitiveSets;
            stats.culledTriangles += primitive.triangleCount;
            continue;
        }
        casterBounds.merge(box);
        indices.push_back(i);
    }

    // Unknown bounds stay in the list. Allow one extra shadow distance upstream for them.
    float extension = stats.invalidBounds ? splitFar : 0.f;
    if (casterBounds.isValid()) {
        extension = (std::max)(extension, casterBounds.getMax().z());
    }
    if (extension > 0.f) {
        extension += 16.f * std::numeric_limits<float>::epsilon() * (std::max)(1.f, extension);
    }
    updateProjection(extension);
}

void ShadowCascade::updateProjection(float extension) {
    const auto& lo = receiverBounds.getMin();
    const auto& hi = receiverBounds.getMax();
    // Move only the orthographic near plane. Keep the receiver far plane and light view fixed.
    projection = Math::Geometry::ortho(lo.x(), hi.x(), lo.y(), hi.y(), -extension, -lo.z());
    frustum = Math::Geometry::Frustumf::fromViewProjection(projection * view);
}

} // Render
} // Graphics
} // lug
