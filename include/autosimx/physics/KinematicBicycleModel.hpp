#pragma once

#include "autosimx/vehicle/VehicleState.hpp"

namespace autosimx::physics {

/**
 * @brief Physical parameters and actuation limits for the kinematic bicycle model (SI units).
 */
struct BicycleParameters {
    double wheelbase{2.7};           ///< Distance between front and rear axles [m]
    double maxSpeed{25.0};           ///< Maximum forward speed [m/s]
    double maxReverseSpeed{5.0};     ///< Maximum reverse speed magnitude [m/s]
    double maxAcceleration{4.5};     ///< Maximum longitudinal acceleration [m/s^2]
    double maxDeceleration{9.0};     ///< Maximum braking deceleration [m/s^2]
    double rollingDeceleration{0.8}; ///< Passive coasting deceleration [m/s^2]
    double maxSteeringAngle{0.60};   ///< Maximum front steering angle magnitude [rad]
    double maxSteeringRate{2.0};     ///< Maximum steering angular rate [rad/s]

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return wheelbase > 0.0 &&
               maxSpeed > 0.0 &&
               maxReverseSpeed >= 0.0 &&
               maxAcceleration > 0.0 &&
               maxDeceleration > 0.0 &&
               rollingDeceleration >= 0.0 &&
               maxSteeringAngle > 0.0 &&
               maxSteeringRate > 0.0;
    }
};

/**
 * @brief Planar rear-axle kinematic bicycle model in SI units.
 */
class KinematicBicycleModel {
public:
    /**
     * @brief Constructs the bicycle model with validated physical parameters.
     * @throws std::invalid_argument if parameters.isValid() is false.
     */
    explicit KinematicBicycleModel(BicycleParameters parameters = {});

    /**
     * @brief Advances the vehicle state by dt seconds under the given control command.
     */
    [[nodiscard]] vehicle::VehicleState step(const vehicle::VehicleState& state,
                                             const vehicle::ControlCommand& command,
                                             double dt) const noexcept;

    /**
     * @brief Clamps a state's speed, steering angle, and wrapped heading to model limits.
     */
    [[nodiscard]] vehicle::VehicleState clampState(const vehicle::VehicleState& state) const noexcept;

    [[nodiscard]] const BicycleParameters& parameters() const noexcept;

    /**
     * @brief Wraps an angle into [-pi, pi].
     */
    [[nodiscard]] static double normalizeAngle(double angleRad) noexcept;

private:
    BicycleParameters parameters_;
};

} // namespace autosimx::physics
