#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

namespace {

using autosimx::core::SimulationConfig;
using autosimx::core::SimulationEngine;
using autosimx::scenario::ScenarioDefinition;
using autosimx::scenario::ScenarioLoader;
using autosimx::traffic::TrafficVehicleConfig;
using autosimx::vehicle::VehicleState;
using autosimx::world::Vec2;

std::string scenario08Path() {
    const std::string dir = ScenarioLoader::findScenariosDirectory();
    return (std::filesystem::path(dir) / "08_3d_intersection_monitor.json").string();
}

TEST(MultiVehicleMonitorTest, LoadsTwoEgosAndFiveTrafficVehiclesFromScenario08) {
    SimulationEngine engine;
    const auto loaded = ScenarioLoader::loadFromFile(scenario08Path(), engine.roadGraph());
    ASSERT_TRUE(loaded.ok) << loaded.errorMessage;

    engine.loadScenario(loaded.scenario);
    EXPECT_EQ(engine.egoCount(), 2U);
    EXPECT_EQ(engine.trafficVehicles().size(), 5U);

    const auto egos = engine.monitoredEgos();
    ASSERT_EQ(egos.size(), 2U);
    EXPECT_EQ(egos[0].label, "Ego-Red");
    EXPECT_EQ(egos[1].label, "Ego-Blue");
    EXPECT_GE(egos[0].trajectory.size(), 2U);
    EXPECT_GE(egos[1].trajectory.size(), 2U);
    EXPECT_FALSE(engine.monitoringLinks().empty());
}

TEST(MultiVehicleMonitorTest, MonitoringLinksAppearInRangeAndDropOffOutOfRange) {
    SimulationConfig cfg;
    cfg.sensorMaxRange = 30.0;
    SimulationEngine engine(cfg);

    ScenarioDefinition sc;
    sc.name = "Range Drop-off Check";
    sc.seed = 42;
    sc.ego.label = "Ego-Red";
    sc.ego.waypoints = {Vec2{0.0, 0.0}, Vec2{120.0, 0.0}};
    sc.ego.initialState = VehicleState{.x = 0.0, .y = 0.0, .heading = 0.0, .speed = 0.0};

    // Traffic vehicle starts ahead within 20 m (< 30 m sensorMaxRange), driving away at 10 m/s
    TrafficVehicleConfig tv;
    tv.id = 1;
    tv.label = "Traffic-1";
    tv.routeNodes = {1, 2, 3}; // (0,0) -> (60,0) -> (120,0)
    tv.loopRoute = false;
    tv.desiredSpeed = 10.0;
    tv.seed = 42;
    tv.initialState = VehicleState{.x = 20.0, .y = 0.0, .heading = 0.0, .speed = 10.0};
    sc.trafficVehicles.push_back(tv);

    // Keep Ego-Red stationary (Manual mode) so Traffic-1 drives out of sensor range
    sc.initialMode = autosimx::core::Mode::Manual;
    engine.loadScenario(sc);

    // Initially at 20 m inside FOV & range -> 1 active monitoring link
    ASSERT_EQ(engine.monitoringLinks().size(), 1U);
    EXPECT_EQ(engine.monitoringLinks().front().egoLabel, "Ego-Red");
    EXPECT_EQ(engine.monitoringLinks().front().targetLabel, "Traffic-1");

    // Advance 3.0 s so Traffic-1 moves past ~45 m (> 30 m maxRange)
    for (int i = 0; i < 150; ++i) {
        engine.step();
    }
    EXPECT_GT(engine.trafficVehicles().front().state().x, 35.0);
    EXPECT_TRUE(engine.monitoringLinks().empty());
}

TEST(MultiVehicleMonitorTest, FixedSeedScenarioProducesDeterministicTrajectoriesAndLinks) {
    SimulationEngine engine;
    const auto loaded = ScenarioLoader::loadFromFile(scenario08Path(), engine.roadGraph());
    ASSERT_TRUE(loaded.ok) << loaded.errorMessage;

    engine.loadScenario(loaded.scenario);
    for (int i = 0; i < 200; ++i) { // 4.0 s
        engine.step();
    }

    const auto egosRun1 = engine.monitoredEgos();
    const auto linksRun1 = engine.monitoringLinks();
    ASSERT_EQ(egosRun1.size(), 2U);

    engine.reset();
    for (int i = 0; i < 200; ++i) {
        engine.step();
    }

    const auto egosRun2 = engine.monitoredEgos();
    const auto linksRun2 = engine.monitoringLinks();

    ASSERT_EQ(egosRun2.size(), 2U);
    EXPECT_DOUBLE_EQ(egosRun1[0].state.x, egosRun2[0].state.x);
    EXPECT_DOUBLE_EQ(egosRun1[0].state.y, egosRun2[0].state.y);
    EXPECT_DOUBLE_EQ(egosRun1[1].state.x, egosRun2[1].state.x);
    EXPECT_DOUBLE_EQ(egosRun1[1].state.y, egosRun2[1].state.y);
    EXPECT_EQ(linksRun1.size(), linksRun2.size());
}

} // namespace
