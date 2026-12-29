#include "PbrLightingReference.hpp"
#include <gtest/gtest.h>

namespace {
using namespace pbr;

TEST(PbrLighting, FresnelUsesTheHalfVector) {
    EXPECT_DOUBLE_EQ(fresnel(1., 0.04), 0.04);
    EXPECT_NEAR(fresnel(0.5, 0.04), 0.07, 1e-14);
    EXPECT_DOUBLE_EQ(fresnel(0., 0.04), 1.);
    EXPECT_DOUBLE_EQ(fresnel(0.3, 1.), 1.);
}

TEST(PbrLighting, GgxUsesPerceptualRoughnessToTheFourthPower) {
    EXPECT_NEAR(ggx(1., 0.05) * pi, 160000., 1e-9);
    EXPECT_NEAR(ggx(0., 0.5) * pi, 1. / 16., 1e-14);
    EXPECT_NEAR(ggx(0.31, 1.) * pi, 1., 1e-14);
}

TEST(PbrLighting, GeometryDistinguishesDirectAndEnvironmentRemapping) {
    constexpr double r = 0.5;
    EXPECT_NEAR(smithSchlick(0.5, 0.5, (1. + r) * (1. + r) / 8.), 1024. / 1681., 1e-14);
    EXPECT_NEAR(smithSchlick(0.5, 0.5, r * r / 2.), 64. / 81., 1e-14);
    EXPECT_DOUBLE_EQ(smithSchlick(1., 1., 0.5), 1.);
    EXPECT_DOUBLE_EQ(smithSchlick(0., 1., 0.5), 0.);
}

TEST(PbrLighting, DirectLightChangesWithAzimuthAtFixedElevation) {
    // V and L are both 60 degrees from N, first aligned and then mirrored.
    EXPECT_NEAR(direct(0.5, 0.5, 0.5, 1., 0.5, 0.5, 0.), 0.07680785807652, 1e-13);
    EXPECT_NEAR(direct(0.5, 0.5, 1., 0.5, 0.5, 0.5, 0.), 0.18259218900961, 1e-13);
    EXPECT_NEAR(direct(1., 1., 1., 1., 0.5, 0.75, 1.), 3. / pi, 1e-14);
    EXPECT_DOUBLE_EQ(direct(1., 0., 0.707, 0.707, 0.5, 1., 0.), 0.);
}

TEST(PbrLighting, SplitSumMatchesIndependentLightHemisphereIntegral) {
    // Independent midpoint integral of D*G*F/(4*N.V) over N.L and azimuth.
    // 4096^2 directions at r=0.1, 1024^2 otherwise. The last column uses F0=0.04.
    struct Point { double nv, r, scale, bias, dielectric; };
    const Point points[] = {
        {0.25, 0.1, 0.741056615, 0.229301481, 0.258943746},
        {0.25, 0.5, 0.609411490, 0.060884362, 0.085260821},
        {0.25, 0.9, 0.536989815, 0.011152795, 0.032632388},
        {0.50, 0.1, 0.958838927, 0.031090241, 0.069443798},
        {0.50, 0.5, 0.728534615, 0.018546443, 0.047687828},
        {0.50, 0.9, 0.475212345, 0.003723931, 0.022732425},
        {0.90, 0.1, 0.998762807, 0.000011871, 0.039962383},
        {0.90, 0.5, 0.870870053, 0.000307593, 0.035142395},
        {0.90, 0.9, 0.420347314, 0.000220912, 0.017034805}
    };
    for (const auto& p : points) {
        SCOPED_TRACE(::testing::Message() << "N.V=" << p.nv << ", r=" << p.r);
        const auto lut = integrateBrdf(p.nv, p.r);
        EXPECT_NEAR(lut.scale, p.scale, 1e-5);
        EXPECT_NEAR(lut.bias, p.bias, 1e-5);
        EXPECT_NEAR(lut.specular(0.04), p.dielectric, 1e-5);
        EXPECT_LE(lut.specular(1.), 1.);
    }
}
} // namespace
