#include "autosimx/perception/VirtualSensor.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

namespace {

using autosimx::perception::VirtualSensor;
using autosimx::perception::VirtualSensorConfig;
using autosimx::vehicle::VehicleState;
using autosimx::world::StaticObstacle;
using autosimx::world::Vec2;

TEST(VirtualSensorTest, DetectsObstacleInsideFovAndRange) {
    VirtualSensorConfig cfg;
    cfg.maxRange = 30.0;
    cfg.fieldOfView = std::numbers::pi / 2.0; // 90 deg (+/- 45 deg)
    cfg.rayCount = 45;
    VirtualSensor sensor(cfg);

    VehicleState ego{};
    ego.x = 0.0;
    ego.y = 0.0;
    ego.heading = 0.0;

    const std::vector<StaticObstacle> obstacles{
        StaticObstacle{.id = 1, .position = Vec2{15.0, 0.0}, .length = 2.0, .width = 2.0, .heading = 0.0}
    };

    const auto scan = sensor.scan(ego, obstacles);
    ASSERT_EQ(scan.detectedObstacles.size(), 1U);
    EXPECT_EQ(scan.detectedObstacles.front().obstacleId, 1U);
    EXPECT_NEAR(scan.detectedObstacles.front().distance, 14.0, 0.1);
}

TEST(VirtualSensorTest, IgnoresObstaclesOutsideFovOrBeyondMaxRange) {
    VirtualSensorConfig cfg;
    cfg.maxRange = 25.0;
    cfg.fieldOfView = std::numbers::pi / 2.0; // +/- 45 deg
    cfg.rayCount = 45;
    VirtualSensor sensor(cfg);

    VehicleState ego{};
    ego.x = 0.0;
    ego.y = 0.0;
    ego.heading = 0.0;

    const std::vector<StaticObstacle> obstacles{
        // Outside FOV (directly to the left at +90 deg)
        StaticObstacle{.id = 10, .position = Vec2{0.0, 10.0}, .length = 2.0, .width = 2.0, .heading = 0.0},
        // Behind ego (-180 deg)
        StaticObstacle{.id = 11, .position = Vec2{-10.0, 0.0}, .length = 2.0, .width = 2.0, .heading = 0.0},
        // Beyond maxRange (center at 30 m, front face at 29 m > 25 m)
        StaticObstacle{.id = 12, .position = Vec2{30.0, 0.0}, .length = 2.0, .width = 2.0, .heading = 0.0}
    };

    const auto scan = sensor.scan(ego, obstacles);
    EXPECT_TRUE(scan.detectedObstacles.empty());
    for (const auto& ray : scan.rays) {
        EXPECT_FALSE(ray.hit);
        EXPECT_DOUBLE_EQ(ray.distance, cfg.maxRange);
    }
}

TEST(VirtualSensorTest, DetectsOtherVehiclesInRangeAndFov) {
    VirtualSensor sensor;
    VehicleState ego{};
    VehicleState other{};
    other.x = 12.0;
    other.y = 1.0;

    const auto scan = sensor.scan(ego, {}, {other});
    ASSERT_EQ(scan.detectedObstacles.size(), 1U);
    EXPECT_TRUE(scan.detectedObstacles.front().isVehicle);
    EXPECT_LT(scan.detectedObstacles.front().distance, 12.0);
}

} // namespace
