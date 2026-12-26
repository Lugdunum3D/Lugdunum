#include <gtest/gtest.h>
#include <limits>
#include <lug/Graphics/Builder/Mesh.hpp>

namespace lug {
namespace Graphics {
namespace {

using Type = Render::Mesh::PrimitiveSet::Attribute::Type;
using Math::Vec3f;

// In a full build Render::Mesh takes ownership of the copied attribute buffers.
struct TestPrimitive : Builder::Mesh::PrimitiveSet {
    ~TestPrimitive() {
        for (const auto& attribute : getAttributes()) {
            delete[] attribute.buffer.data;
        }
    }

    template <size_t N>
    void positions(const float (&points)[N][3]) {
        addAttributeBuffer(points, sizeof(points[0]), N, Type::Position);
    }
};

TEST(PrimitiveBounds, KeepsExplicitBounds) {
    TestPrimitive primitive;
    const float points[][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    primitive.setLocalBounds({Vec3f(-2), Vec3f(2)});
    primitive.positions(points);
    EXPECT_EQ(primitive.getLocalBounds().getMin(), Vec3f(-2));
    EXPECT_EQ(primitive.getLocalBounds().getMax(), Vec3f(2));
}

TEST(PrimitiveBounds, FlatTriangleIgnoresOtherAttributes) {
    TestPrimitive primitive;
    const float points[][3] = {{2, 5, 3}, {6, 1, 3}, {4, 3, 3}};
    const float normals[][3] = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
    primitive.addAttributeBuffer(normals, sizeof(normals[0]), 3, Type::Normal);
    EXPECT_FALSE(primitive.getLocalBounds().isValid());
    primitive.positions(points);
    EXPECT_EQ(primitive.getLocalBounds().getMin(), (Vec3f{2, 1, 3}));
    EXPECT_EQ(primitive.getLocalBounds().getMax(), (Vec3f{6, 5, 3}));
}

TEST(PrimitiveBounds, CubeAndNegativeGeometryHaveIndependentBounds) {
    TestPrimitive cube;
    const float corners[][3] = {
        {-1, -1, -1}, {-1, -1, 1}, {-1, 1, -1}, {-1, 1, 1},
        {1, -1, -1}, {1, -1, 1}, {1, 1, -1}, {1, 1, 1}
    };
    cube.positions(corners);

    TestPrimitive negative;
    const float points[][3] = {{-7, -3, -9}, {-3, -5, -6}, {-6, -8, -2}};
    negative.setLocalBounds({});
    negative.positions(points);
    EXPECT_EQ(negative.getLocalBounds().getMin(), (Vec3f{-7, -8, -9}));
    EXPECT_EQ(negative.getLocalBounds().getMax(), (Vec3f{-3, -3, -2}));
    EXPECT_EQ(cube.getLocalBounds().getMin(), Vec3f(-1));
    EXPECT_EQ(cube.getLocalBounds().getMax(), Vec3f(1));
}

TEST(PrimitiveBounds, DoesNotPublishPartialOrUnsupportedBounds) {
    TestPrimitive invalid;
    const float points[][3] = {{1, 1, 1}, {2, std::numeric_limits<float>::infinity(), 3}};
    invalid.positions(points);
    EXPECT_FALSE(invalid.getLocalBounds().isValid());

    TestPrimitive unsupported;
    const float xy[] = {1, 2, 3, 4};
    unsupported.addAttributeBuffer(xy, 2 * sizeof(float), 2, Type::Position);
    EXPECT_FALSE(unsupported.getLocalBounds().isValid());
}

} // namespace
} // Graphics
} // lug
