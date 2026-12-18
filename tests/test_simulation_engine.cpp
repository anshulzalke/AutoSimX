#include "autosimx/core/SimulationConfig.hpp"
#include "autosimx/core/SimulationEngine.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>

namespace {

using autosimx::core::SimulationConfig;
using autosimx::core::SimulationEngine;
using autosimx::vehicle::ControlCommand;

TEST(SimulationEngineTest, InitialStateMatchesDefaults) {
    SimulationEngine engine;

    EXPECT_FALSE(engine.isPaused());
    EXPECT_DOUBLE_EQ(engine.simulationTime(), 0.0);
    EXPECT_EQ(engine.stepCount(), 0U);
    EXPECT_DOUBLE_EQ(engine.config().timeStep, 0.02);

    const auto& state = engine.vehicleState();
    EXPECT_DOUBLE_EQ(state.x, 0.0);
    EXPECT_DOUBLE_EQ(state.y, 0.0);
    EXPECT_DOUBLE_EQ(state.heading, 0.0);
    EXPECT_DOUBLE_EQ(state.speed, 0.0);
    EXPECT_DOUBLE_EQ(state.steeringAngle, 0.0);
    EXPECT_DOUBLE_EQ(state.acceleration, 0.0);
}

TEST(SimulationEngineTest, RejectsInvalidConfiguration) {
    SimulationConfig badConfig;
    badConfig.timeStep = 0.0;
    EXPECT_THROW(SimulationEngine{badConfig}, std::invalid_argument);

    SimulationConfig badWheelbase;
    badWheelbase.wheelbase = -1.0;
    EXPECT_THROW(SimulationEngine{badWheelbase}, std::invalid_argument);
}

TEST(SimulationEngineTest, AcceleratesAndMovesForwardAlongHeading) {
    SimulationEngine engine;
    engine.setControlCommand(ControlCommand{.throttle = 1.0, .brake = 0.0, .targetSteeringAngle = 0.0});

    for (int i = 0; i < 50; ++i) { // 1.0 s at 50 Hz
        engine.step();
    }

    EXPECT_EQ(engine.stepCount(), 50U);
    EXPECT_NEAR(engine.simulationTime(), 1.0, 1e-12);

    const auto& state = engine.vehicleState();
    EXPECT_GT(state.speed, 4.0);
    EXPECT_GT(state.x, 2.0);
    EXPECT_NEAR(state.y, 0.0, 1e-9);
    EXPECT_NEAR(state.heading, 0.0, 1e-9);
}

TEST(SimulationEngineTest, SteeringTurnsVehicleInPositiveYawDirection) {
    SimulationEngine engine;
    engine.setControlCommand(ControlCommand{.throttle = 1.0, .brake = 0.0, .targetSteeringAngle = 0.35});

    for (int i = 0; i < 75; ++i) { // 1.5 s
        engine.step();
    }

    const auto& state = engine.vehicleState();
    EXPECT_GT(state.steeringAngle, 0.0);
    EXPECT_GT(state.heading, 0.0);
    EXPECT_GT(state.y, 0.0);
    EXPECT_GT(state.x, 0.0);
}

TEST(SimulationEngineTest, ClampsForwardReverseSpeedAndSteeringLimits) {
    SimulationConfig config;
    config.maxSpeed = 12.0;
    config.maxReverseSpeed = 4.0;
    config.maxSteeringAngle = 0.5;
    config.maxAcceleration = 6.0;

    SimulationEngine engine(config);

    // Drive forward past saturation with excessive steering command
    engine.setControlCommand(ControlCommand{.throttle = 5.0, .brake = 0.0, .targetSteeringAngle = 2.0});
    for (int i = 0; i < 250; ++i) {
        engine.step();
    }

    EXPECT_LE(engine.vehicleState().speed, config.maxSpeed + 1e-12);
    EXPECT_NEAR(engine.vehicleState().speed, config.maxSpeed, 1e-9);
    EXPECT_LE(engine.vehicleState().steeringAngle, config.maxSteeringAngle + 1e-12);
    EXPECT_NEAR(engine.vehicleState().steeringAngle, config.maxSteeringAngle, 1e-9);

    // Brake to stop, then reverse past reverse saturation
    engine.setControlCommand(ControlCommand{.throttle = 0.0, .brake = 1.0, .targetSteeringAngle = -2.0});
    for (int i = 0; i < 150; ++i) {
        engine.step();
    }
    EXPECT_NEAR(engine.vehicleState().speed, 0.0, 1e-9);
    EXPECT_NEAR(engine.vehicleState().steeringAngle, -config.maxSteeringAngle, 1e-9);

    engine.setControlCommand(ControlCommand{.throttle = -2.0, .brake = 0.0, .targetSteeringAngle = -2.0});
    for (int i = 0; i < 150; ++i) {
        engine.step();
    }
    EXPECT_GE(engine.vehicleState().speed, -config.maxReverseSpeed - 1e-12);
    EXPECT_NEAR(engine.vehicleState().speed, -config.maxReverseSpeed, 1e-9);
}

TEST(SimulationEngineTest, PauseStopsAdvancementAndResetRestoresInitialState) {
    SimulationEngine engine;
    engine.setControlCommand(ControlCommand{.throttle = 1.0, .brake = 0.0, .targetSteeringAngle = 0.25});

    engine.advance(0.20); // 10 steps at 0.02 s (within maxAccumulatedTime = 0.25 s)
    ASSERT_EQ(engine.stepCount(), 10U);
    const auto savedState = engine.vehicleState();

    engine.pause();
    EXPECT_TRUE(engine.isPaused());
    engine.step();
    engine.advance(0.20);

    EXPECT_EQ(engine.stepCount(), 10U);
    EXPECT_DOUBLE_EQ(engine.vehicleState().x, savedState.x);
    EXPECT_DOUBLE_EQ(engine.vehicleState().speed, savedState.speed);

    engine.resume();
    EXPECT_FALSE(engine.isPaused());
    engine.step();
    EXPECT_EQ(engine.stepCount(), 11U);

    engine.reset();
    EXPECT_EQ(engine.stepCount(), 0U);
    EXPECT_DOUBLE_EQ(engine.simulationTime(), 0.0);
    EXPECT_DOUBLE_EQ(engine.vehicleState().x, 0.0);
    EXPECT_DOUBLE_EQ(engine.vehicleState().y, 0.0);
    EXPECT_DOUBLE_EQ(engine.vehicleState().heading, 0.0);
    EXPECT_DOUBLE_EQ(engine.vehicleState().speed, 0.0);
    EXPECT_DOUBLE_EQ(engine.vehicleState().steeringAngle, 0.0);
}

} // namespace
