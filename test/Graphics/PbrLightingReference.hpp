#pragma once

#include <array>
#include <cmath>

namespace pbr {

// One linear channel. All directions are unit length, r is perceptual roughness.
// Reference equations before the shader's numerical guards and FP16 storage.
constexpr double pi = 3.14159265358979323846;

inline double fresnel(double vDotH, double f0) {
    const double x = 1. - vDotH;
    return f0 + (1. - f0) * x * x * x * x * x;
}

inline double ggx(double nDotH, double r) {
    const double alpha = r * r;
    const double a2 = alpha * alpha;
    const double cos2 = nDotH * nDotH;
    const double denominator = (1. - cos2) + a2 * cos2;
    return a2 / (pi * denominator * denominator);
}

inline double smithSchlick(double nDotV, double nDotL, double k) {
    const auto g1 = [k](double cosine) { return cosine / (cosine + k * (1. - cosine)); };
    return g1(nDotV) * g1(nDotL);
}

// Outgoing radiance for unit incident radiance, including the projected area.
inline double direct(double nDotV, double nDotL, double nDotH, double vDotH,
                     double r, double albedo, double metallic) {
    if (nDotV <= 0. || nDotL <= 0.) {
        return 0.;
    }
    const double f = fresnel(vDotH, 0.04 * (1. - metallic) + albedo * metallic);
    const double g = smithSchlick(nDotV, nDotL, (1. + r) * (1. + r) / 8.);
    const double diffuse = (1. - f) * (1. - metallic) * albedo / pi;
    return diffuse * nDotL + ggx(nDotH, r) * g * f / (4. * nDotV);
}

struct SplitSum {
    double scale;
    double bias;

    double specular(double f0) const { return f0 * scale + bias; }
};

// Integrate the two Schlick coefficients for a white environment, nDotV > 0.
// Midpoint quadrature over GGX half vectors, independent of the GPU Hammersley sequence.
inline SplitSum integrateBrdf(double nDotV, double r) {
    constexpr unsigned count = 512;
    const double vx = std::sqrt(1. - nDotV * nDotV);
    const double alpha = r * r;
    std::array<double, count> cosPhi{};
    for (unsigned i = 0; i < count; ++i) {
        cosPhi[i] = std::cos(pi * (i + 0.5) / count); // Symmetry about the view plane.
    }

    SplitSum sum{};
    for (unsigned i = 0; i < count; ++i) {
        // Substitute u = 1 - t^2 in the inverse GGX CDF to resolve the tail.
        const double t = (i + 0.5) / count;
        const double nh = t / std::sqrt(t * t + alpha * alpha * (1. - t * t));
        const double sinTheta = std::sqrt(1. - nh * nh);
        for (double c : cosPhi) {
            const double vh = nDotV * nh + vx * sinTheta * c;
            const double nl = 2. * vh * nh - nDotV;
            if (nl <= 0.) {
                continue;
            }
            const double weight = 2. * t * smithSchlick(nDotV, nl, alpha / 2.) * vh / (nh * nDotV);
            const double fc = fresnel(vh, 0.);
            sum.scale += weight * (1. - fc);
            sum.bias += weight * fc;
        }
    }
    return {sum.scale / (count * count), sum.bias / (count * count)};
}

} // namespace pbr
