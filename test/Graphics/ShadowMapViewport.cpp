#include <gtest/gtest.h>
#include "ShadowMapViewport.hpp"

namespace {
using lug::Math::Vec2f;
using lug::Math::Vec2i;

TEST(ShadowMapViewport, ZoomKeepsTheCenterAndReturnsToTheFullMap) {
    ShadowMapViewport viewport;
    viewport.drag(0.5f, -0.5f);
    EXPECT_EQ(viewport.origin(), Vec2f(0.f));
    for (int zoom : {2, 4, 2, 1}) {
        viewport.setZoom(zoom);
        EXPECT_EQ(viewport.texel(0.5f, 0.5f, 1024), Vec2i(512));
        EXPECT_FLOAT_EQ(viewport.span(), 1.f / zoom);
    }
    EXPECT_EQ(viewport.origin(), Vec2f(0.f));
}

TEST(ShadowMapViewport, DragFollowsThePointerAndStopsAtEveryEdge) {
    ShadowMapViewport viewport;
    viewport.setZoom(4);
    viewport.drag(0.5f, -0.5f);
    EXPECT_EQ(viewport.origin(), (Vec2f{0.25f, 0.5f}));
    for (float dx : {-2.f, 2.f}) {
        for (float dy : {-2.f, 2.f}) {
            viewport.drag(dx * 2, dy * 2);
            EXPECT_FLOAT_EQ(viewport.origin().x(), dx > 0 ? 0.f : 0.75f);
            EXPECT_FLOAT_EQ(viewport.origin().y(), dy > 0 ? 0.f : 0.75f);
        }
    }
    viewport.setZoom(2);
    EXPECT_EQ(viewport.origin(), Vec2f(0.f));
}

TEST(ShadowMapViewport, LayerFollowsReconfigurationWithoutLosingPanOrZoom) {
    ShadowMapViewport viewport;
    viewport.setZoom(4);
    viewport.drag(-0.2f, 0.1f);
    const auto origin = viewport.origin();
    viewport.selectLayer(3, 4);
    EXPECT_EQ(viewport.layer(), 3u);
    viewport.selectLayer(viewport.layer(), 2);
    EXPECT_EQ(viewport.layer(), 1u);
    viewport.selectLayer(viewport.layer(), 1);
    EXPECT_EQ(viewport.layer(), 0u);
    viewport.selectLayer(3, 0);
    EXPECT_EQ(viewport.layer(), 0u);
    EXPECT_EQ(viewport.zoom(), 4);
    EXPECT_EQ(viewport.origin(), origin);
}

TEST(ShadowMapViewport, ConvertsHoverToTexelsWithoutWrapping) {
    ShadowMapViewport viewport;
    EXPECT_EQ(viewport.texel(0.f, 0.f, 1024), Vec2i(0));
    EXPECT_EQ(viewport.texel(1.f, 1.f, 1024), Vec2i(1023));
    viewport.setZoom(2);
    EXPECT_EQ(viewport.texel(0.f, 0.5f, 512), (Vec2i{128, 256}));
    viewport.drag(-1.f, 1.f);
    EXPECT_EQ(viewport.texel(1.f, 0.f, 2048), (Vec2i{2047, 0}));
    viewport.setZoom(4);
    EXPECT_EQ(viewport.texel(0.5f, 0.5f, 1024), (Vec2i{768, 256}));
}
} // namespace
