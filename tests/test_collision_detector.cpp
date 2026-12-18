#include "autosimx/safety/CollisionDetector.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

namespace {

using autosimx::safety::CollisionDetector;
using autosimx::safety::OrientedBox;
using autosimx::world::Vec2;

TEST(CollisionDetectorTest, DetectsOverlappingBoxesAndSeparatesDisjointBoxes) {
    const OrientedBox a{.center = Vec2{0.0, 0.0}, .halfLength = 2.0, .halfWidth = 1.0, .heading = 0.0};
    const OrientedBox overlapping{.center = Vec2{3.5, 0.5}, .halfLength = 2.0, .halfWidth = 1.0, .heading = 0.0};
    const OrientedBox separated{.center = Vec2{6.0, 0.0}, .halfLength = 1.5, .halfWidth = 1.0, .heading = 0.0};

    EXPECT_TRUE(CollisionDetector::intersects(a, overlapping));
    EXPECT_DOUBLE_EQ(CollisionDetector::distanceBetween(a, overlapping), 0.0);

    EXPECT_FALSE(CollisionDetector::intersects(a, separated));
    EXPECT_NEAR(CollisionDetector::distanceBetween(a, separated), 2.5, 1e-9);
}

TEST(CollisionDetectorTest, HandlesRotatedObbEdgeCasesAccurately) {
    // 45-degree rotated long thin box whose AABB would overlap a nearby box,
    // but whose true rotated OBB is clearly separated!
    constexpr double k45Deg = std::numbers::pi / 4.0;
    const OrientedBox rotated{
        .center = Vec2{0.0, 0.0},
        .halfLength = 4.0,
        .halfWidth = 0.5,
        .heading = k45Deg
    };

    // Along (-sin 45, cos 45) normal, thickness is only 0.5 m.
    // Place probe box 1.2 m along that normal -> clearly separated despite AABB overlap.
    const double nx = -std::sin(k45Deg);
    const double ny =  std::cos(k45Deg);
    const OrientedBox clearProbe{
        .center = Vec2{1.8 * nx, 1.8 * ny},
        .halfLength = 0.5,
        .halfWidth = 0.5,
        .heading = k45Deg
    };
    EXPECT_FALSE(CollisionDetector::intersects(rotated, clearProbe));
    EXPECT_NEAR(CollisionDetector::distanceBetween(rotated, clearProbe), 0.8, 1e-9);

    // Move probe closer along normal so boxes overlap
    const OrientedBox hitProbe{
        .center = Vec2{0.8 * nx, 0.8 * ny},
        .halfLength = 0.5,
        .halfWidth = 0.5,
        .heading = k45Deg
    };
    EXPECT_TRUE(CollisionDetector::intersects(rotated, hitProbe));
    EXPECT_DOUBLE_EQ(CollisionDetector::distanceBetween(rotated, hitProbe), 0.0);
}

} // namespace
