#include "autosimx/physics/KinematicBicycleModel.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>

namespace {

using autosimx::physics::BicycleParameters;
using autosimx::physics::KinematicBicycleModel;
using autosimx::vehicle::ControlCommand;
using autosimx::vehicle::VehicleState;

TEST(KinematicBicycleModelTest, RejectsInvalidParameters) {
    BicycleParameters badWheelbase;
    badWheelbase.wheelbase = 0.0;
    EXPECT_THROW(KinematicBicycleModel{badWheelbase}, std::invalid_argument);
}

TEST(KinematicBicycleModelTest, StraightMotionAdvancesAlongHeading) {
    KinematicBicycleModel model;
    VehicleState state{};
    state.speed = 10.0;
    state.heading = 0.0;

    // Coasting slightly or holding zero acceleration via small throttle? Use zero steering & constant speed check:
    // Give throttle = 0 with rollingDeceleration = 0 for exact constant-speed straight check
    BicycleParameters params;
    params.rollingDeceleration = 0.0;
    KinematicBicycleModel frictionless(params);

    const ControlCommand cmd{.throttle = 0.0, .brake = 0.0, .targetSteeringAngle = 0.0};
    for (int i = 0; i < 50; ++i) { // 1.0 s
        state = frictionless.step(state, cmd, 0.02);
    }

    EXPECT_NEAR(state.x, 10.0, 1e-9);
    EXPECT_NEAR(state.y, 0.0, 1e-9);
    EXPECT_NEAR(state.heading, 0.0, 1e-9);
}

TEST(KinematicBicycleModelTest, TurningFollowsBicycleYawRateAndRadius) {
    BicycleParameters params;
    params.wheelbase = 2.7;
    params.rollingDeceleration = 0.0;
    params.maxSteeringAngle = 0.6;
    params.maxSteeringRate = 100.0; // instant steering for analytical radius check
    KinematicBicycleModel model(params);

    const double steer = 0.25;
    const double speed = 8.0;
    const double expectedRadius = params.wheelbase / std::tan(steer);
    const double expectedYawRate = speed / expectedRadius;

    VehicleState state{};
    state.speed = speed;
    state.steeringAngle = steer;

    const ControlCommand cmd{.throttle = 0.0, .brake = 0.0, .targetSteeringAngle = steer};
    constexpr double dt = 0.02;
    constexpr int steps = 50; // 1.0 s
    for (int i = 0; i < steps; ++i) {
        state = model.step(state, cmd, dt);
    }

    const double totalTime = steps * dt;
    EXPECT_NEAR(state.heading, expectedYawRate * totalTime, 1e-6);

    // Center of curvature from origin (heading = 0) is (0, expectedRadius)
    const double distToCenter = std::hypot(state.x - 0.0, state.y - expectedRadius);
    EXPECT_NEAR(distToCenter, expectedRadius, 0.02);
}

TEST(KinematicBicycleModelTest, ClampsSpeedAndSteeringWithinLimits) {
    BicycleParameters params;
    params.maxSpeed = 15.0;
    params.maxReverseSpeed = 4.0;
    params.maxSteeringAngle = 0.45;
    params.maxAcceleration = 5.0;
    KinematicBicycleModel model(params);

    VehicleState state{};
    const ControlCommand forwardSat{.throttle = 3.0, .brake = 0.0, .targetSteeringAngle = 1.5};
    for (int i = 0; i < 200; ++i) {
        state = model.step(state, forwardSat, 0.02);
    }
    EXPECT_NEAR(state.speed, params.maxSpeed, 1e-9);
    EXPECT_NEAR(state.steeringAngle, params.maxSteeringAngle, 1e-9);

    const ControlCommand reverseSat{.throttle = -3.0, .brake = 0.0, .targetSteeringAngle = -1.5};
    for (int i = 0; i < 300; ++i) {
        state = model.step(state, reverseSat, 0.02);
    }
    EXPECT_NEAR(state.speed, -params.maxReverseSpeed, 1e-9);
    EXPECT_NEAR(state.steeringAngle, -params.maxSteeringAngle, 1e-9);
}

} // namespace
