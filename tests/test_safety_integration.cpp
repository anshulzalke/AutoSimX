#include "autosimx/core/SimulationEngine.hpp"

#include <gtest/gtest.h>

#include <cmath>

namespace {

using autosimx::core::Mode;
using autosimx::core::PlannerStatus;
using autosimx::core::SimulationConfig;
using autosimx::core::SimulationEngine;
using autosimx::core::TargetStatus;
using autosimx::vehicle::ControlCommand;
using autosimx::world::ObstaclePreset;
using autosimx::world::StaticObstacle;
using autosimx::world::Vec2;

TEST(SafetyIntegrationTest, EmergencyBrakingStopsVehicleBeforeCollision) {
    SimulationEngine engine;
    engine.addStaticObstacle(StaticObstacle{
        .position = Vec2{25.0, 0.0},
        .length = 2.5,
        .width = 3.0,
        .heading = 0.0
    });

    // Manual driver floors throttle directly toward obstacle
    engine.setControlCommand(ControlCommand{.throttle = 1.0, .brake = 0.0, .targetSteeringAngle = 0.0});

    bool sawAeb = false;
    for (int i = 0; i < 300; ++i) {
        engine.step();
        if (engine.plannerStatus() == PlannerStatus::EmergencyBrake) {
            sawAeb = true;
        }
    }

    EXPECT_TRUE(sawAeb);
    EXPECT_GE(engine.emergencyBrakeCount(), 1U);
    EXPECT_EQ(engine.collisionCount(), 0U);
    EXPECT_NEAR(engine.vehicleState().speed, 0.0, 1e-6);
    EXPECT_LT(engine.vehicleState().x, 24.0);
}

TEST(SafetyIntegrationTest, AvoidsPartialBlockageAndReachesDestinationWithoutCollision) {
    SimulationEngine engine;
    engine.applyObstaclePreset(ObstaclePreset::PartialBlockage);

    // Default N1 (0,0) -> N7 (120,50) passes Parked Van on N1 -> N6
    const auto route = engine.planRoute(1, 7, true);
    ASSERT_TRUE(route.found);

    bool sawAvoidance = false;
    for (int step = 0; step < 3000; ++step) {
        engine.step();
        if (engine.plannerStatus() == PlannerStatus::AvoidingObstacle) {
            sawAvoidance = true;
        }
        if (engine.targetStatus() == TargetStatus::DestinationReached) {
            break;
        }
    }

    EXPECT_TRUE(sawAvoidance);
    EXPECT_EQ(engine.collisionCount(), 0U);
    EXPECT_EQ(engine.targetStatus(), TargetStatus::DestinationReached);
    EXPECT_LE(engine.distanceToGoal(), engine.config().goalTolerance);
}

TEST(SafetyIntegrationTest, BlockedRoadTriggersSafeStopWithoutColliding) {
    SimulationEngine engine;
    engine.applyObstaclePreset(ObstaclePreset::BlockedRoad);

    const auto route = engine.planRoute(1, 7, true);
    ASSERT_TRUE(route.found);

    bool sawSafeStop = false;
    for (int step = 0; step < 1000; ++step) {
        engine.step();
        if (engine.plannerStatus() == PlannerStatus::SafeStop) {
            sawSafeStop = true;
        }
    }

    EXPECT_TRUE(sawSafeStop);
    EXPECT_EQ(engine.collisionCount(), 0U);
    EXPECT_NE(engine.targetStatus(), TargetStatus::DestinationReached);
    EXPECT_NEAR(engine.vehicleState().speed, 0.0, 1e-6);
}

TEST(SafetyIntegrationTest, RecordsCollisionAndBlocksPenetrationWhenAebDisabled) {
    SimulationConfig cfg;
    cfg.emergencyBrakingEnabled = false;
    SimulationEngine engine(cfg);

    engine.addStaticObstacle(StaticObstacle{
        .position = Vec2{12.0, 0.0},
        .length = 2.0,
        .width = 4.0,
        .heading = 0.0
    });

    engine.setControlCommand(ControlCommand{.throttle = 1.0, .brake = 0.0, .targetSteeringAngle = 0.0});
    for (int step = 0; step < 250; ++step) {
        engine.step();
    }

    EXPECT_GE(engine.collisionCount(), 1U);
    EXPECT_EQ(engine.plannerStatus(), PlannerStatus::Collision);
    EXPECT_DOUBLE_EQ(engine.vehicleState().speed, 0.0);
    // Vehicle must not tunnel past the obstacle center at x = 12 m
    EXPECT_LT(engine.vehicleState().x, 10.5);
}

} // namespace
