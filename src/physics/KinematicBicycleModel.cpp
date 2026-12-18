#include "autosimx/physics/KinematicBicycleModel.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace autosimx::physics {

namespace {

constexpr double kZeroSpeedEpsilon = 1e-6;

double applyDecelerationTowardZero(double speed, double deceleration, double dt) noexcept {
    if (std::abs(speed) <= kZeroSpeedEpsilon) {
        return 0.0;
    }
    const double delta = deceleration * dt;
    if (std::abs(speed) <= delta) {
        return 0.0;
    }
    return speed > 0.0 ? (speed - delta) : (speed + delta);
}

} // namespace

KinematicBicycleModel::KinematicBicycleModel(BicycleParameters parameters)
    : parameters_(parameters) {
    if (!parameters_.isValid()) {
        throw std::invalid_argument("BicycleParameters contains invalid physical limits.");
    }
}

vehicle::VehicleState KinematicBicycleModel::step(const vehicle::VehicleState& state,
                                                  const vehicle::ControlCommand& command,
                                                  double dt) const noexcept {
    vehicle::VehicleState next = clampState(state);
    if (dt <= 0.0) {
        next.acceleration = 0.0;
        return next;
    }

    // 1. Steering angle tracking with slew-rate limit and mechanical angle clamp
    const double clampedTargetSteer = std::clamp(
        command.targetSteeringAngle,
        -parameters_.maxSteeringAngle,
        parameters_.maxSteeringAngle
    );
    const double maxSteerDelta = parameters_.maxSteeringRate * dt;
    const double steerError = clampedTargetSteer - next.steeringAngle;
    const double steerStep = std::clamp(steerError, -maxSteerDelta, maxSteerDelta);
    next.steeringAngle = std::clamp(
        next.steeringAngle + steerStep,
        -parameters_.maxSteeringAngle,
        parameters_.maxSteeringAngle
    );

    // 2. Longitudinal speed update with braking, throttle, or rolling drag
    const double throttle = std::clamp(command.throttle, -1.0, 1.0);
    const double brake = std::clamp(command.brake, 0.0, 1.0);

    const double previousSpeed = next.speed;
    double updatedSpeed = previousSpeed;

    if (brake > 0.0) {
        updatedSpeed = applyDecelerationTowardZero(
            previousSpeed,
            brake * parameters_.maxDeceleration,
            dt
        );
    } else if (std::abs(throttle) > kZeroSpeedEpsilon) {
        updatedSpeed = previousSpeed + (throttle * parameters_.maxAcceleration) * dt;
    } else {
        updatedSpeed = applyDecelerationTowardZero(
            previousSpeed,
            parameters_.rollingDeceleration,
            dt
        );
    }

    updatedSpeed = std::clamp(updatedSpeed, -parameters_.maxReverseSpeed, parameters_.maxSpeed);
    next.speed = updatedSpeed;
    next.acceleration = (updatedSpeed - previousSpeed) / dt;

    // 3. Planar kinematic bicycle integration (midpoint integration)
    const double avgSpeed = 0.5 * (previousSpeed + updatedSpeed);
    const double yawRate = (avgSpeed / parameters_.wheelbase) * std::tan(next.steeringAngle);
    const double midHeading = next.heading + 0.5 * yawRate * dt;

    next.x += avgSpeed * std::cos(midHeading) * dt;
    next.y += avgSpeed * std::sin(midHeading) * dt;
    next.heading = normalizeAngle(next.heading + yawRate * dt);

    return next;
}

vehicle::VehicleState KinematicBicycleModel::clampState(const vehicle::VehicleState& state) const noexcept {
    vehicle::VehicleState clamped = state;
    clamped.speed = std::clamp(clamped.speed, -parameters_.maxReverseSpeed, parameters_.maxSpeed);
    clamped.steeringAngle = std::clamp(
        clamped.steeringAngle,
        -parameters_.maxSteeringAngle,
        parameters_.maxSteeringAngle
    );
    clamped.heading = normalizeAngle(clamped.heading);
    return clamped;
}

const BicycleParameters& KinematicBicycleModel::parameters() const noexcept {
    return parameters_;
}

double KinematicBicycleModel::normalizeAngle(double angleRad) noexcept {
    constexpr double kPi = std::numbers::pi;
    constexpr double kTwoPi = 2.0 * kPi;

    double wrapped = std::fmod(angleRad + kPi, kTwoPi);
    if (wrapped < 0.0) {
        wrapped += kTwoPi;
    }
    return wrapped - kPi;
}

} // namespace autosimx::physics
