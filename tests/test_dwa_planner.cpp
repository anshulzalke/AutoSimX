#include "autosimx/planning/DWAPlanner.hpp"
#include "autosimx/safety/CollisionDetector.hpp"

#include <gtest/gtest.h>

#include <vector>

namespace {

using autosimx::perception::DetectedObstacle;
using autosimx::physics::BicycleParameters;
using autosimx::planning::DWAConfig;
using autosimx::planning::DWAPlanner;
using autosimx::planning::DWAResult;
using autosimx::safety::CollisionDetector;
using autosimx::safety::OrientedBox;
using autosimx::vehicle::VehicleState;
using autosimx::world::Vec2;

TEST(DWAPlannerTest, ChoosesSafeAvoidanceTrajectoryAroundPartialObstacle) {
    DWAConfig cfg;
    cfg.safetyMargin = 0.40;
    DWAPlanner planner(cfg);
    BicycleParameters params;

    VehicleState ego{};
    ego.x = 0.0;
    ego.y = 0.0;
    ego.heading = 0.0;
    ego.speed = 6.0;

    // Obstacle centered slightly below centerline at x = 11 m -> left (+Y) side is open
    const std::vector<DetectedObstacle> obstacles{
        DetectedObstacle{
            .obstacleId = 1,
            .center = Vec2{11.0, -0.5},
            .length = 2.5,
            .width = 2.0,
            .heading = 0.0,
            .distance = 10.0,
            .bearingLocal = 0.0
        }
    };

    const auto result = planner.plan(ego, Vec2{25.0, 0.0}, 8.0, params, obstacles);
    ASSERT_EQ(result.status, DWAResult::Status::Ok);
    EXPECT_GT(result.safeCandidates, 0U);
    EXPECT_LT(result.safeCandidates, result.evaluatedCandidates); // colliding straight trajectories rejected
    EXPECT_GE(result.minPredictedClearance, cfg.safetyMargin);
    EXPECT_GT(result.targetSteeringAngle, 0.0); // steers left (+Y) around obstacle
    EXPECT_GE(result.bestTrajectory.size(), 2U);
}

TEST(DWAPlannerTest, ReturnsSafeStopWhenRoadIsCompletelyBlocked) {
    DWAConfig cfg;
    cfg.safetyMargin = 0.40;
    cfg.maxCorridorDeviation = 4.5;
    DWAPlanner planner(cfg);
    BicycleParameters params;

    VehicleState ego{};
    ego.x = 0.0;
    ego.y = 0.0;
    ego.heading = 0.0;
    ego.speed = 8.0;

    const std::vector<Vec2> refPath{{0.0, 0.0}, {40.0, 0.0}};

    // Wide barricade blocking the entire road corridor
    const std::vector<DetectedObstacle> obstacles{
        DetectedObstacle{
            .obstacleId = 2,
            .center = Vec2{11.0, 0.0},
            .length = 2.2,
            .width = 12.0,
            .heading = 0.0,
            .distance = 9.9,
            .bearingLocal = 0.0
        }
    };

    const auto result = planner.plan(ego, Vec2{30.0, 0.0}, 8.0, params, obstacles, refPath);
    EXPECT_EQ(result.status, DWAResult::Status::SafeStop);
    EXPECT_EQ(result.safeCandidates, 0U);
    EXPECT_DOUBLE_EQ(result.targetSpeed, 0.0);
    EXPECT_TRUE(result.bestTrajectory.empty());
}

} // namespace
