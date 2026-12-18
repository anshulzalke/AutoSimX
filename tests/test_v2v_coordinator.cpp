#include "autosimx/coordination/V2VCoordinator.hpp"
#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

namespace {

using autosimx::coordination::V2VAgentInput;
using autosimx::coordination::V2VCoordinator;
using autosimx::coordination::V2VSignal;
using autosimx::core::SimulationEngine;
using autosimx::scenario::ScenarioLoader;
using autosimx::vehicle::VehicleState;
using autosimx::world::Vec2;

std::string scenario08Path() {
    const std::string dir = ScenarioLoader::findScenariosDirectory();
    return (std::filesystem::path(dir) / "08_3d_intersection_monitor.json").string();
}

TEST(V2VCoordinatorTest, NegotiatesProceedAndYieldingWithoutDeadlock) {
    V2VCoordinator coordinator;

    // Car A closer (ETA = (16 - 10.5) / 6 = 0.92 s), Car B further (ETA = (26 - 10.5) / 5 = 3.10 s)
    // Both paths cross at (0, 0)
    const std::vector<V2VAgentInput> agents{
        V2VAgentInput{
            .vehicleId = "Ego-Red",
            .isEgo = true,
            .egoIndex = 0,
            .state = VehicleState{.x = -16.0, .y = 0.0, .heading = 0.0, .speed = 6.0},
            .path = {Vec2{-16.0, 0.0}, Vec2{0.0, 0.0}, Vec2{16.0, 0.0}},
            .basePriority = 2
        },
        V2VAgentInput{
            .vehicleId = "Ego-Blue",
            .isEgo = true,
            .egoIndex = 1,
            .state = VehicleState{.x = 0.0, .y = -22.0, .heading = 1.570796, .speed = 5.0},
            .path = {Vec2{0.0, -22.0}, Vec2{0.0, 0.0}, Vec2{0.0, 16.0}},
            .basePriority = 2
        }
    };

    const auto msgs = coordinator.evaluate(agents, 0.02);
    ASSERT_EQ(msgs.size(), 2U);
    EXPECT_EQ(msgs[0].signal, V2VSignal::Proceed);
    EXPECT_EQ(msgs[1].signal, V2VSignal::Yielding);
    EXPECT_EQ(msgs[1].yieldToId, "Ego-Red");
    EXPECT_FALSE(msgs[1].reason.empty());

    // Simulate persistent conflict past maxYieldWaitSeconds (4.5 s) -> deadlock fallback releases Ego-Blue
    for (int i = 0; i < 230; ++i) { // 4.6 s
        (void)coordinator.evaluate(agents, 0.02);
    }
    const auto postTimeout = coordinator.evaluate(agents, 0.02);
    EXPECT_EQ(postTimeout[1].signal, V2VSignal::Proceed);
}

TEST(V2VCoordinatorTest, ContinuousLoopKeepsVehiclesMovingOverExtendedRun) {
    SimulationEngine engine;
    const auto loaded = ScenarioLoader::loadFromFile(scenario08Path(), engine.roadGraph());
    ASSERT_TRUE(loaded.ok) << loaded.errorMessage;

    engine.loadScenario(loaded.scenario);
    ASSERT_TRUE(engine.continuousLoop());

    // Run 1,500 fixed steps (30.0 s simulation time)
    double egoRedMaxDistFromStart = 0.0;
    double egoBlueMaxDistFromStart = 0.0;
    int activeMotionChecks = 0;

    for (int step = 0; step < 1500; ++step) {
        engine.step();
        const auto egos = engine.monitoredEgos();
        ASSERT_EQ(egos.size(), 2U);

        egoRedMaxDistFromStart = std::max(
            egoRedMaxDistFromStart,
            std::hypot(egos[0].state.x - (-24.0), egos[0].state.y - (-2.25))
        );
        egoBlueMaxDistFromStart = std::max(
            egoBlueMaxDistFromStart,
            std::hypot(egos[1].state.x - 26.0, egos[1].state.y - 2.25)
        );

        if (step % 150 == 149) {
            int movingCount = 0;
            for (const auto& ego : egos) {
                if (std::abs(ego.state.speed) > 0.5) ++movingCount;
            }
            for (const auto& tv : engine.trafficVehicles()) {
                if (std::abs(tv.state().speed) > 0.5) ++movingCount;
            }
            if (movingCount >= 5) {
                ++activeMotionChecks;
            }
        }
    }

    EXPECT_EQ(engine.collisionCount(), 0U);
    EXPECT_GT(egoRedMaxDistFromStart, 35.0);
    EXPECT_GT(egoBlueMaxDistFromStart, 35.0);
    EXPECT_GE(activeMotionChecks, 8);
    EXPECT_FALSE(engine.v2vMessages().empty());
}

TEST(V2VCoordinatorTest, ContinuousV2VRunIsDeterministicWithFixedSeed) {
    SimulationEngine engine;
    const auto loaded = ScenarioLoader::loadFromFile(scenario08Path(), engine.roadGraph());
    ASSERT_TRUE(loaded.ok) << loaded.errorMessage;

    engine.loadScenario(loaded.scenario);
    for (int i = 0; i < 600; ++i) {
        engine.step();
    }
    const auto egos1 = engine.monitoredEgos();
    const auto msgs1 = engine.v2vMessages();

    engine.reset();
    for (int i = 0; i < 600; ++i) {
        engine.step();
    }
    const auto egos2 = engine.monitoredEgos();
    const auto msgs2 = engine.v2vMessages();

    ASSERT_EQ(egos1.size(), egos2.size());
    ASSERT_EQ(msgs1.size(), msgs2.size());
    for (std::size_t i = 0; i < egos1.size(); ++i) {
        EXPECT_DOUBLE_EQ(egos1[i].state.x, egos2[i].state.x);
        EXPECT_DOUBLE_EQ(egos1[i].state.y, egos2[i].state.y);
        EXPECT_EQ(egos1[i].v2vSignal, egos2[i].v2vSignal);
    }
}

} // namespace
