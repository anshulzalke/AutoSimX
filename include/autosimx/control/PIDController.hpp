#pragma once

namespace autosimx::control {

/**
 * @brief Gains and saturation bounds for a discrete PID controller with anti-windup.
 */
struct PIDConfig {
    double kp{1.6};
    double ki{0.25};
    double kd{0.05};
    double minOutput{-9.0};
    double maxOutput{4.5};
    double maxIntegral{10.0};

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return kp >= 0.0 &&
               ki >= 0.0 &&
               kd >= 0.0 &&
               minOutput < maxOutput &&
               maxIntegral >= 0.0;
    }
};

/**
 * @brief Discrete-time PID controller with output clamping and conditional-integration anti-windup.
 */
class PIDController {
public:
    /**
     * @brief Constructs PID controller with validated gains and limits.
     * @throws std::invalid_argument if config.isValid() is false.
     */
    explicit PIDController(PIDConfig config = {});

    /**
     * @brief Computes clamped control output for `error` over timestep `dt` [s].
     */
    [[nodiscard]] double update(double error, double dt) noexcept;

    /**
     * @brief Clears accumulated integral and derivative history.
     */
    void reset() noexcept;

    [[nodiscard]] double integralState() const noexcept;
    [[nodiscard]] const PIDConfig& config() const noexcept;

private:
    PIDConfig config_;
    double integral_{0.0};
    double previousError_{0.0};
    bool hasPreviousError_{false};
};

} // namespace autosimx::control
