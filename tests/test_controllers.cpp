#include "autosimx/control/PIDController.hpp"
#include "autosimx/control/PurePursuitController.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

namespace {

using autosimx::control::PIDConfig;
using autosimx::control::PIDController;
using autosimx::control::PurePursuitConfig;
using autosimx::control::PurePursuitController;
using autosimx::vehicle::VehicleState;
using autosimx::world::Vec2;

TEST(PurePursuitControllerTest, SteeringSignAndClamping) {
    PurePursuitConfig cfg;
    cfg.wheelbase = 2.7;
    cfg.minLookAhead = 4.0;
    cfg.maxLookAhead = 12.0;
    cfg.maxSteeringAngle = 0.50;
    PurePursuitController controller(cfg);

    VehicleState state{};
    state.x = 0.0;
    state.y = 0.0;
    state.heading = 0.0;
    state.speed = 5.0;

    // Target to the left (+Y) -> positive steering
    const std::vector<Vec2> leftPath{{0.0, 0.0}, {6.0, 3.0}, {12.0, 6.0}};
    const auto leftOut = controller.compute(state, leftPath);
    EXPECT_TRUE(leftOut.hasTarget);
    EXPECT_GT(leftOut.steeringAngle, 0.0);
    EXPECT_LE(leftOut.steeringAngle, cfg.maxSteeringAngle);

    // Target sharply to the right (-Y) -> negative steering, clamped within -maxSteeringAngle
    controller.reset();
    const std::vector<Vec2> sharpRightPath{{0.0, 0.0}, {2.0, -10.0}};
    const auto rightOut = controller.compute(state, sharpRightPath);
    EXPECT_TRUE(rightOut.hasTarget);
    EXPECT_LT(rightOut.steeringAngle, 0.0);
    EXPECT_GE(rightOut.steeringAngle, -cfg.maxSteeringAngle);
    EXPECT_NEAR(rightOut.steeringAngle, -cfg.maxSteeringAngle, 1e-6);
}

TEST(PurePursuitControllerTest, HandlesEmptyPathAndCollocatedPointSafely) {
    PurePursuitController controller;
    VehicleState state{};

    const auto emptyOut = controller.compute(state, {});
    EXPECT_FALSE(emptyOut.hasTarget);
    EXPECT_DOUBLE_EQ(emptyOut.steeringAngle, 0.0);
    EXPECT_FALSE(std::isnan(emptyOut.steeringAngle));

    const auto samePointOut = controller.compute(state, {{0.0, 0.0}});
    EXPECT_TRUE(samePointOut.hasTarget);
    EXPECT_DOUBLE_EQ(samePointOut.steeringAngle, 0.0);
    EXPECT_FALSE(std::isnan(samePointOut.steeringAngle));
}

TEST(PIDControllerTest, ConvergesToSteadyStateTarget) {
    PIDConfig cfg;
    cfg.kp = 1.8;
    cfg.ki = 0.5;
    cfg.kd = 0.05;
    cfg.minOutput = -9.0;
    cfg.maxOutput = 4.5;
    PIDController pid(cfg);

    double speed = 0.0;
    const double targetSpeed = 10.0;
    constexpr double dt = 0.02;

    for (int i = 0; i < 600; ++i) { // 12 s closed-loop settling
        const double accel = pid.update(targetSpeed - speed, dt);
        speed += accel * dt;
    }

    EXPECT_NEAR(speed, targetSpeed, 0.05);
}

TEST(PIDControllerTest, AntiWindupPreventsIntegralSaturationRunaway) {
    PIDConfig cfg;
    cfg.kp = 2.0;
    cfg.ki = 1.5;
    cfg.kd = 0.0;
    cfg.minOutput = -5.0;
    cfg.maxOutput = 5.0;
    cfg.maxIntegral = 20.0;
    PIDController pid(cfg);

    // Large sustained positive error saturating output at +5.0
    for (int i = 0; i < 500; ++i) {
        const double out = pid.update(10.0, 0.02);
        EXPECT_DOUBLE_EQ(out, cfg.maxOutput);
    }

    // Integral must stay near 0 (frozen by conditional integration) rather than winding up to 20.0
    EXPECT_NEAR(pid.integralState(), 0.0, 0.15);

    // When error reverses, output responds immediately without sluggish windup delay
    const double reverseOut = pid.update(-3.0, 0.02);
    EXPECT_LT(reverseOut, 0.0);
}

} // namespace
