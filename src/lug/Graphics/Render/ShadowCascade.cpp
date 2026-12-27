#include <lug/Graphics/Render/ShadowCascade.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <lug/Graphics/Render/RenderScene.hpp>
#include <lug/Math/Geometry/Transform.hpp>

namespace lug {
namespace Graphics {
namespace Render {

namespace {

// A 3x3 PCF kernel interpolated between texel centers can touch four texels per axis.
// Reserve the same support for all sampling modes so switching filters keeps the grid fixed.
constexpr uint32_t filterGuardTexels = 2;

// Measure offsets before translating the camera so the radius is independent of its position.
float sliceRadius(const std::array<Math::Vec3f, 8>& corners, const Math::Vec3f& center,
                  const Math::Mat4x4f& cameraToWorld) {
    float localSquared = 0.f;
    float worldSquared = 0.f;
    for (const auto& corner : corners) {
        const Math::Vec3f offset = corner - center;
        const Math::Vec3f worldOffset(cameraToWorld * Math::Vec4f{offset, 0.f});
        localSquared = (std::max)(localSquared, offset.squaredLength());
        worldSquared = (std::max)(worldSquared, worldOffset.squaredLength());
    }
    // A rigid camera must keep exactly the same scale under rotation. Allow scaled parents too.
    const float tolerance = 16.f * std::numeric_limits<float>::epsilon();
    const float squared = std::abs(worldSquared - localSquared) <= tolerance * localSquared ? localSquared : worldSquared;
    return std::sqrt(squared) * (1.f + tolerance);
}

} // namespace

ShadowCascadeLayout ShadowCascadeLayout::compute(float cameraNear, float cameraFar,
                                                 const DirectionalShadowSettings& settings, bool orthographic) {
    const auto count = settings.cascadeCount;
    const float lambda = settings.splitLambda;
    const float blend = settings.transitionFraction;
    if (!count || count > MaxShadowCascades || !std::isfinite(cameraFar) || !std::isfinite(settings.maxDistance) ||
        !(lambda >= 0.f && lambda <= 1.f && blend >= 0.f && blend <= 1.f)) {
        return {};
    }
    const float farDepth = (std::min)(cameraFar, settings.maxDistance);
    if (!(cameraNear >= 0.f && cameraNear < farDepth) || (!orthographic && cameraNear == 0.f)) {
        return {};
    }

    ShadowCascadeLayout layout;
    layout.count = count;
    const double n = cameraNear;
    const double f = farDepth;
    float start = cameraNear;
    for (uint8_t i = 0; i < count; ++i) {
        auto& interval = layout.intervals[i];
        interval.nearDepth = start;
        if (i + 1 == count) {
            // Keep the exact endpoint, including the original single-map case.
            interval.farDepth = interval.blendStart = farDepth;
            break;
        }

        const double t = static_cast<double>(i + 1) / count;
        const double uniform = n + (f - n) * t;
        double split = uniform;
        if (!orthographic && lambda > 0.f) {
            const double logarithmic = n * std::pow(f / n, t);
            split = (1.0 - lambda) * uniform + lambda * logarithmic;
        }
        // Check the actual float boundaries consumed by the projection and shader.
        const float end = static_cast<float>(split);
        if (!(start < end && end < farDepth)) {
            return {};
        }
        interval.farDepth = end;
        interval.blendStart = static_cast<float>((1.0 - blend) * end + static_cast<double>(blend) * start);
        start = end;
    }
    return layout;
}

ShadowCascade ShadowCascade::fit(const Math::Mat4x4f& cameraToWorld, const Math::Mat4x4f& cameraProjection,
                                 float splitNear, float splitFar, const Math::Vec3f& lightDirection,
                                 uint32_t resolution, bool stabilize) {
    const bool stabilized = resolution && stabilize;
    // Measure both margins in texels of the final map, before computing the pitch.
    const double usableTexels = static_cast<double>(resolution) - 2 * filterGuardTexels - (stabilized ? 1 : 0);
    if (resolution && usableTexels <= 0.0) {
        return {};
    }

    const float length = lightDirection.length();
    const float projectionDet = cameraProjection.det();
    const float worldDet = cameraToWorld.det();
    if (!(splitNear >= 0.f && splitNear < splitFar) ||
        !std::isfinite(splitFar) ||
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
    std::array<Math::Vec3f, 8> corners;
    std::size_t cornerIndex = 0;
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
                corners[cornerIndex++] = point;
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
    const float depth = hi.z() - lo.z() + 2.f * margin;
    if (stabilized) {
        result.stabilized = true;
        Math::Vec3f center(0.f);
        for (const auto& corner : corners) {
            center += corner;
        }
        center = center / static_cast<float>(corners.size());
        const auto lightCenter = cameraToLight * center;
        const float radius = sliceRadius(corners, center, cameraToWorld);

        // The snapped center can move by half a texel on either axis.
        const float halfExtent = static_cast<float>(static_cast<double>(radius) * resolution / usableTexels);
        if (!(halfExtent > 0.f) || !std::isfinite(halfExtent)) {
            return {};
        }
        const double texel = 2.0 * halfExtent / resolution;
        const auto snap = [texel](float value) {
            return static_cast<float>(std::round(value / texel) * texel);
        };
        // Keep the projection symmetric even far from the world origin.
        result.view(0, 3) = -snap(lightCenter.x());
        result.view(1, 3) = -snap(lightCenter.y());
        result.projectionBounds = {{-halfExtent, -halfExtent, -depth}, {halfExtent, halfExtent, 0.f}};

        // Keep only casters that can affect the slice or a neighboring filter sample.
        const float guard = margin + static_cast<float>(filterGuardTexels * texel);
        const float tx = result.view(0, 3);
        const float ty = result.view(1, 3);
        result.receiverBounds = {
            {(std::max)(-halfExtent, lo.x() + tx - guard), (std::max)(-halfExtent, lo.y() + ty - guard), -depth},
            {(std::min)(halfExtent, hi.x() + tx + guard), (std::min)(halfExtent, hi.y() + ty + guard), 0.f}
        };
    } else {
        // A tight rectangular projection has a different texel pitch on each axis.
        const double padScale = resolution ? filterGuardTexels / usableTexels : 0.0;
        const float padX = margin + static_cast<float>((hi.x() - lo.x() + 2.0 * margin) * padScale);
        const float padY = margin + static_cast<float>((hi.y() - lo.y() + 2.0 * margin) * padScale);
        result.receiverBounds = {{lo.x() - padX, lo.y() - padY, -depth},
                                 {hi.x() + padX, hi.y() + padY, 0.f}};
        result.projectionBounds = result.receiverBounds;
    }
    result.updateProjection(0.f);
    if (!result.isValid()) {
        return {};
    }
    result.mapResolution = resolution;
    result.splitNear = splitNear;
    result.splitFar = splitFar;
    return result;
}

float ShadowCascade::getNormalizedDepthBias() const {
    // Use the final depth range, including the extension for off-camera casters.
    const float range = lightFar - lightNear;
    if (!mapResolution || !isValid() || range <= 0.f) {
        return 0.f;
    }
    const auto extent = projectionBounds.getSize();
    const float offset = depthBiasTexels * (std::max)(extent.x(), extent.y()) / (mapResolution * range);
    return std::isfinite(offset) && offset > 0.f ? offset : 0.f;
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
    const auto& lo = projectionBounds.getMin();
    const auto& hi = projectionBounds.getMax();
    // Move only the orthographic near plane. Keep the receiver far plane and light view fixed.
    lightNear = extension > 0.f ? -extension : 0.f;
    lightFar = -lo.z();
    projection = Math::Geometry::ortho(lo.x(), hi.x(), lo.y(), hi.y(), lightNear, lightFar);
    frustum = Math::Geometry::Frustumf::fromViewProjection(projection * view);
}

} // Render
} // Graphics
} // lug
