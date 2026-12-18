#include "autosimx/control/PIDController.hpp"

#include <algorithm>
#include <stdexcept>

namespace autosimx::control {

PIDController::PIDController(PIDConfig config)
    : config_(config) {
    if (!config_.isValid()) {
        throw std::invalid_argument("PIDConfig contains invalid gains or output limits.");
    }
}

double PIDController::update(double error, double dt) noexcept {
    if (dt <= 0.0) {
        return std::clamp(config_.kp * error + config_.ki * integral_,
                          config_.minOutput,
                          config_.maxOutput);
    }

    const double proportional = config_.kp * error;

    double derivative = 0.0;
    if (hasPreviousError_) {
        derivative = config_.kd * ((error - previousError_) / dt);
    }
    previousError_ = error;
    hasPreviousError_ = true;

    const double candidateIntegral = std::clamp(
        integral_ + error * dt,
        -config_.maxIntegral,
        config_.maxIntegral
    );

    const double unclamped = proportional + config_.ki * candidateIntegral + derivative;
    const double clamped = std::clamp(unclamped, config_.minOutput, config_.maxOutput);

    // Conditional-integration anti-windup: freeze integral when saturated in error's direction
    const bool saturatedHigh = (unclamped > config_.maxOutput) && (error > 0.0);
    const bool saturatedLow  = (unclamped < config_.minOutput) && (error < 0.0);
    if (!saturatedHigh && !saturatedLow) {
        integral_ = candidateIntegral;
    }

    return clamped;
}

void PIDController::reset() noexcept {
    integral_ = 0.0;
    previousError_ = 0.0;
    hasPreviousError_ = false;
}

double PIDController::integralState() const noexcept {
    return integral_;
}

const PIDConfig& PIDController::config() const noexcept {
    return config_;
}

} // namespace autosimx::control
