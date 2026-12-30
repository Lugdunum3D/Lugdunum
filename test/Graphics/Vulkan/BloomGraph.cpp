#include <gtest/gtest.h>
#include <algorithm>
#include <iterator>
#include <lug/Graphics/Vulkan/Render/BloomGraph.hpp>

namespace {
using namespace lug::Graphics::Vulkan::Render::BloomGraph;

TEST(BloomGraph, TracksBothBlurLevelsCompositeAndHdrExport) {
    for (unsigned i = 0; i < 4; ++i) {
        const bool vertical = passes[i].op == Op::Vertical;
        EXPECT_EQ(vertical, plan.before[i].sample[0]);
        EXPECT_EQ(vertical, plan.before[i].color);
    }
    for (bool transition : plan.before[4].sample) {
        EXPECT_TRUE(transition);
    }
    EXPECT_FALSE(plan.before[4].color);
    EXPECT_TRUE(plan.before[5].sample[0]);
    EXPECT_FALSE(plan.before[5].color);
}

TEST(BloomGraph, FollowsInputsEvenWhenIndependentPassesAreInterleaved) {
    Pass sequence[passCount];
    std::copy(std::begin(passes), std::end(passes), sequence);
    std::swap(sequence[1], sequence[2]);
    const auto interleaved = compile(sequence);
    ASSERT_TRUE(interleaved.valid);
    EXPECT_FALSE(interleaved.before[1].color);
    EXPECT_TRUE(interleaved.before[2].sample[0]);
    EXPECT_TRUE(interleaved.before[2].color);
}

TEST(BloomGraph, RejectsInvalidDependencies) {
    Pass sequence[passCount];
    std::copy(std::begin(passes), std::end(passes), sequence);
    sequence[0].inputs[0] = HalfTemp; // No producer yet.
    EXPECT_FALSE(compile(sequence).valid);
    sequence[0].inputs[0] = FullTemp; // Feedback.
    EXPECT_FALSE(compile(sequence).valid);
    sequence[0] = passes[0];
    sequence[4].inputs[2] = Full; // Duplicate input, Half never sampled.
    EXPECT_FALSE(compile(sequence).valid);
    sequence[4] = passes[4];
    sequence[5].inputs[0] = Scene; // HDR needs Blend.
    EXPECT_FALSE(compile(sequence).valid);
}

TEST(BloomGraph, KeepsBlitInputsAndTheClearedCompositeIntactUntilUse) {
    Pass sequence[passCount] = {
        {Op::Composite, Blend, {Scene, Full, Half}},
        {Op::Horizontal, FullTemp, {Blend}},
        {Op::Vertical, Full, {FullTemp}},
        {Op::Horizontal, HalfTemp, {Full}},
        {Op::Composite, Blend, {HalfTemp, Full, Half}},
        {Op::Export, Unused, {Blend}}
    };
    EXPECT_FALSE(compile(sequence).valid);
    sequence[0] = {Op::Horizontal, Full, {Half}};
    sequence[1] = {Op::Vertical, FullTemp, {Full}};
    sequence[4].inputs[2] = Scene; // Keep all exit layouts valid despite overwriting the first blit.
    EXPECT_FALSE(compile(sequence).valid);
}
} // namespace
