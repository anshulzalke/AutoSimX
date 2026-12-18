#include "autosimx/core/SimulationEngine.hpp"

#include <gtest/gtest.h>

#include <cmath>

namespace {

using autosimx::core::Mode;
using autosimx::core::SimulationConfig;
using autosimx::core::SimulationEngine;
using autosimx::core::TargetStatus;
using autosimx::world::NodeId;

TEST(AutonomousIntegrationTest, PlansAndDrivesFromStartToDestination) {
    SimulationEngine engine;
    const auto& graph = engine.roadGraph();

    // Multi-segment route with a turn: N0 (-60, 0) -> N1 (0, 0) -> N6 (60, 50) -> N7 (120, 50)
    constexpr NodeId startId = 0;
    constexpr NodeId goalId = 7;

    const auto route = engine.planRoute(startId, goalId, true);
    ASSERT_TRUE(route.found);
    EXPECT_EQ(engine.mode(), Mode::Autonomous);
    EXPECT_EQ(engine.targetStatus(), TargetStatus::Driving);

    // Run deterministic fixed-timestep loop up to 45 s (2250 steps at 50 Hz)
    for (int step = 0; step < 2250; ++step) {
        engine.step();
        if (engine.targetStatus() == TargetStatus::DestinationReached) {
            break;
        }
    }

    EXPECT_EQ(engine.targetStatus(), TargetStatus::DestinationReached);
    EXPECT_LE(engine.distanceToGoal(), engine.config().goalTolerance);
    EXPECT_LE(std::abs(engine.vehicleState().speed), engine.config().stopSpeedTolerance);

    const auto goalPos = graph.node(goalId).position;
    EXPECT_NEAR(engine.vehicleState().x, goalPos.x, engine.config().goalTolerance);
    EXPECT_NEAR(engine.vehicleState().y, goalPos.y, engine.config().goalTolerance);
}

TEST(AutonomousIntegrationTest, DrivesNinetyDegreeCornerRouteCleanly) {
    SimulationEngine engine;

    // 90-degree intersection turn: N1 (0, 0) -> N2 (60, 0) -> N10 (60, -50)
    constexpr NodeId startId = 1;
    constexpr NodeId goalId = 10;

    const auto route = engine.planRoute(startId, goalId, true);
    ASSERT_TRUE(route.found);

    for (int step = 0; step < 2000; ++step) {
        engine.step();
        if (engine.targetStatus() == TargetStatus::DestinationReached) {
            break;
        }
    }

    EXPECT_EQ(engine.targetStatus(), TargetStatus::DestinationReached);
    EXPECT_LE(engine.distanceToGoal(), engine.config().goalTolerance);
}

TEST(AutonomousIntegrationTest, RejectsUnreachableDestinationGracefully) {
    SimulationEngine engine;

    // N11 is a one-way entry ramp with outbound edge only
    const auto route = engine.planRoute(1, 11, true);
    EXPECT_FALSE(route.found);
    EXPECT_FALSE(route.errorMessage.empty());
    EXPECT_EQ(engine.targetStatus(), TargetStatus::NoRoute);
    EXPECT_FALSE(engine.activeRoute().found);
}

} // namespace
