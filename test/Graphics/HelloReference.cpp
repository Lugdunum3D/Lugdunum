#include <gtest/gtest.h>
#include "Reference.hpp"
#include <initializer_list>

namespace {

bool parse(hello::Reference& ref, std::initializer_list<const char*> args) {
    return ref.parse(static_cast<int>(args.size()), args.begin());
}

TEST(HelloReference, KeepsLegacyDefaultsAndRejectsAmbiguousOptions) {
    hello::Reference defaults;
    ASSERT_TRUE(parse(defaults, {"hello"}));
    EXPECT_FALSE(defaults.enabled());
    EXPECT_FALSE(defaults.noMsaa);
    EXPECT_GT(defaults.lightingPreset().directional, 0.f);

    for (auto bad : {"--view=visor", "--reference=", "--reference=studio", "--no-msaa"}) {
        hello::Reference ref;
        EXPECT_FALSE(parse(ref, {"hello", bad}));
    }
    for (auto bad : {"--view=unknown", "--reference=legacy", "--view=front", "--no-msaa"}) {
        hello::Reference ref;
        EXPECT_FALSE(parse(ref, {"hello", "--reference=pex", "--view=visor", "--no-msaa", bad}));
    }
}

TEST(HelloReference, IsolatesIlluminationModelAndBackdrop) {
    hello::Reference a, b, c, d, e;
    ASSERT_TRUE(parse(a, {"hello", "--reference=legacy"}));
    ASSERT_TRUE(parse(b, {"hello", "--reference=monument"}));
    ASSERT_TRUE(parse(c, {"hello", "--reference=workshop"}));
    ASSERT_TRUE(parse(d, {"hello", "--reference=khronos"}));
    ASSERT_TRUE(parse(e, {"hello", "--view=visor", "--reference=pex"}));
    EXPECT_STREQ(a.lightingPreset().environment, b.lightingPreset().environment);
    EXPECT_STRNE(b.lightingPreset().environment, c.lightingPreset().environment);
    for (const auto* ref : {&b, &c, &d, &e}) {
        EXPECT_EQ(0.f, ref->lightingPreset().ambient);
        EXPECT_EQ(0.f, ref->lightingPreset().directional);
    }
    EXPECT_FALSE(c.khronos());
    EXPECT_TRUE(d.khronos() && e.khronos());
    EXPECT_STREQ(c.lightingPreset().environment, d.lightingPreset().environment);
    EXPECT_STREQ(d.lightingPreset().environment, e.lightingPreset().environment);
    EXPECT_STRNE(d.lightingPreset().background, e.lightingPreset().background);
}

TEST(HelloReference, FramesTranslatedBoundsAndRejectsDegenerateModels) {
    hello::Pose pose;
    hello::Reference ref;
    EXPECT_FALSE(ref.frame({}, pose));
    EXPECT_FALSE(ref.frame({{1.f, 2.f, 3.f}, {1.f, 2.f, 3.f}}, pose));
    const lug::Math::Geometry::BoundingBoxf bounds{{1.f, 0.f, -2.f}, {3.f, 4.f, 2.f}};
    ASSERT_TRUE(ref.frame(bounds, pose));
    EXPECT_TRUE(pose.target == bounds.getCenter());
    EXPECT_NEAR(-14.48528f, pose.eye.z(), 1.e-4f);
    ref.view = "three-quarter";
    ASSERT_TRUE(ref.frame(bounds, pose));
    EXPECT_NEAR(6.f, lug::Math::Vec3f(pose.eye - pose.target).length(), 1.e-5f);
    ref.view = "visor";
    ASSERT_TRUE(ref.frame(bounds, pose));
    EXPECT_NEAR(4.5f, lug::Math::Vec3f(pose.eye - pose.target).length(), 1.e-5f);
}

} // namespace
