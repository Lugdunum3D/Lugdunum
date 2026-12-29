#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace pbr {

// Linear RGB, row-major from the top left. Shared by the CPU and GPU charts.
using Rgb = std::array<double, 3>;
constexpr unsigned chartSide = 4;
constexpr std::array<Rgb, chartSide * chartSide> chart{{
    {{0., 0., 0.}},    {{0.001, 0.001, 0.001}}, {{0.18, 0.18, 0.18}}, {{0.5, 0.5, 0.5}},
    {{1., 1., 1.}},    {{1.2, 1.2, 1.2}},       {{1.5, 1.5, 1.5}},    {{2., 2., 2.}},
    {{2.4, 2.4, 2.4}}, {{4., 4., 4.}},          {{8., 8., 8.}},       {{1., 0., 0.}},
    {{0., 1., 0.}},    {{0., 0., 1.}},          {{4., 1., 0.18}},     {{0.001, 2., 8.}}
}};

// Round half up for the CPU reference. Allow one code of GPU rounding error.
inline std::uint8_t quantizeUnorm8(double value) {
    if (!(value > 0.)) { // Also guard against converting NaN to an integer.
        return 0;
    }
    if (value >= 1.) {
        return 255;
    }
    return static_cast<std::uint8_t>(std::round(value * 255.));
}

inline double applyExposure(double linear, double compensationEv) {
    return linear * std::exp2(compensationEv);
}

// Algebraic reduction of the rational curve in resources/shaders/hdr.frag.
// Eliminating the constant terms avoids cancellation near black.
inline double uncharted2(double x) {
    return x * (42. * x + 5.) / (x * (45. * x + 150.) + 18.);
}

constexpr double toneMappingGain = 4.5;
constexpr double whitePoint = 11.2;
constexpr double outputGamma = 2.2;

inline double gammaEncode(double linear) {
    return std::pow(linear, 1. / outputGamma);
}

// Standard sRGB transfer on [0, 1]. The current shader uses gammaEncode.
inline double linearToSrgb(double linear) {
    return linear <= 0.0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1. / 2.4) - 0.055;
}

inline double srgbToLinear(double encoded) {
    return encoded <= 0.04045 ? encoded / 12.92 : std::pow((encoded + 0.055) / 1.055, 2.4);
}

// One non-negative color channel of a fully covered pixel, without bloom.
// Expose intermediate values to distinguish scene clipping from SDR clipping.
struct Channel {
    double stored;
    double exposed;
    double mapped;
    double encoded;
    std::uint8_t sdr;
};

inline Channel evaluateOutput(double stored, double compensationEv) {
    const double exposed = toneMappingGain * applyExposure(stored, compensationEv);
    const double mapped = uncharted2(exposed) / uncharted2(whitePoint);
    const double encoded = gammaEncode(mapped);
    return {stored, exposed, mapped, encoded, quantizeUnorm8(encoded)};
}

// The final pass loads an UNORM destination and adds the gamma-encoded
// shader output. Quantize after blending, using the resolved destination.
inline std::uint8_t compositeUnorm8(const Channel& source, double background) {
    return quantizeUnorm8(source.encoded + background);
}

inline Channel evaluateLegacyPipeline(double linear, double compensationEv = 0.) {
    return evaluateOutput(quantizeUnorm8(linear) / 255., compensationEv);
}

// Accept either adjacent binary16 value when storage rounds a non-negative
// linear input. Exactly representable inputs must survive unchanged.
inline bool matchesFp16Storage(double linear, double stored) {
    if (!(linear >= 0. && linear <= 65504.)) {
        return false;
    }
    int exponent;
    std::frexp(linear, &exponent);
    const double step = std::ldexp(1., exponent < -13 ? -24 : exponent - 11);
    return stored == std::floor(linear / step) * step || stored == std::ceil(linear / step) * step;
}

// Ideal floating-point storage. Keep the historical exposure and transfer
// to isolate the effect of the intermediate render target.
inline Channel evaluateHdrPipeline(double linear, double compensationEv = 0.) {
    return evaluateOutput(linear, compensationEv);
}

} // namespace pbr
