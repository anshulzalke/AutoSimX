#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

namespace {

using autosimx::core::PlannerStatus;
using autosimx::core::SimulationEngine;
using autosimx::core::TargetStatus;
using autosimx::scenario::ScenarioLoader;

std::string scenarioPath(const std::string& filename) {
    const std::string dir = ScenarioLoader::findScenariosDirectory();
    return (std::filesystem::path(dir) / filename).string();
}

TEST(TrafficIntegrationTest, SignalIntersectionScenarioCompletesWithoutCollision) {
    SimulationEngine engine;
    const auto loaded = ScenarioLoader::loadFromFile(
        scenarioPath("04_traffic_signal_intersection.json"),
        engine.roadGraph()
    );
    ASSERT_TRUE(loaded.ok) << loaded.errorMessage;

    engine.loadScenario(loaded.scenario);
    ASSERT_EQ(engine.roadGraph().trafficLights().size(), 2U);
    ASSERT_EQ(engine.trafficVehicles().size(), 1U);

    // Ego starts at (-60,0) facing red light at x = -5.5 (red = 9.0 s).
    // Verify it stops/waits cleanly and later proceeds on green to goal N3 (120, 0).
    bool waitedNearRed = false;
    for (int i = 0; i < 2500; ++i) { // up to 50 s
        engine.step();
        if (engine.simulationTime() < 9.0 &&
            engine.vehicleState().x > -20.0 &&
            engine.vehicleState().x < -5.5 &&
            engine.vehicleState().speed < 0.5) {
            waitedNearRed = true;
        }
        if (engine.targetStatus() == TargetStatus::DestinationReached) {
            break;
        }
    }

    EXPECT_TRUE(waitedNearRed);
    EXPECT_EQ(engine.collisionCount(), 0U);
    EXPECT_EQ(engine.targetStatus(), TargetStatus::DestinationReached);
}

TEST(TrafficIntegrationTest, BlockedRoadScenarioTriggersSafeStop) {
    SimulationEngine engine;
    const auto loaded = ScenarioLoader::loadFromFile(
        scenarioPath("05_blocked_road.json"),
        engine.roadGraph()
    );
    ASSERT_TRUE(loaded.ok) << loaded.errorMessage;

    engine.loadScenario(loaded.scenario);

    bool sawSafeStop = false;
    for (int i = 0; i < 1000; ++i) {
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

TEST(TrafficIntegrationTest, MultipleVehiclesScenarioIsDeterministicAndCollisionFree) {
    SimulationEngine engine;
    const auto loaded = ScenarioLoader::loadFromFile(
        scenarioPath("07_multiple_vehicles.json"),
        engine.roadGraph()
    );
    ASSERT_TRUE(loaded.ok) << loaded.errorMessage;

    engine.loadScenario(loaded.scenario);
    ASSERT_EQ(engine.trafficVehicles().size(), 3U);

    for (int i = 0; i < 500; ++i) { // 10 s run
        engine.step();
    }
    EXPECT_EQ(engine.collisionCount(), 0U);
    const auto firstEgo = engine.vehicleState();
    const auto firstTv0 = engine.trafficVehicles()[0].state();

    // Reset must reproduce identical deterministic states
    engine.reset();
    for (int i = 0; i < 500; ++i) {
        engine.step();
    }
    EXPECT_DOUBLE_EQ(engine.vehicleState().x, firstEgo.x);
    EXPECT_DOUBLE_EQ(engine.vehicleState().y, firstEgo.y);
    EXPECT_DOUBLE_EQ(engine.trafficVehicles()[0].state().x, firstTv0.x);
    EXPECT_DOUBLE_EQ(engine.trafficVehicles()[0].state().y, firstTv0.y);
}

} // namespace
