#pragma once

namespace autosimx::vehicle {

/**
 * @brief Kinematic and dynamic state of a vehicle in SI units.
 *
 * World coordinate frame: +X right, +Y up (counter-clockwise positive yaw).
 */
struct VehicleState {
    double x{0.0};             ///< World X position [m]
    double y{0.0};             ///< World Y position [m]
    double heading{0.0};       ///< Yaw angle [rad], 0 along +X, CCW positive
    double speed{0.0};         ///< Longitudinal velocity [m/s]
    double steeringAngle{0.0}; ///< Front wheel steering angle [rad]
    double acceleration{0.0};  ///< Actual longitudinal acceleration [m/s^2]

    // Extended powertrain & telemetry state (SI / percentage)
    double fuelPercent{100.0};       ///< Remaining fuel level [0, 100]%
    double batteryPercent{100.0};    ///< Auxiliary / EV battery SOC [0, 100]%
    double engineTempC{88.0};        ///< Coolant / engine temperature [deg C]
    double distanceTraveledM{0.0};   ///< Cumulative distance traveled [m]
};

/**
 * @brief Driver or controller actuation command.
 */
struct ControlCommand {
    double throttle{0.0};            ///< Normalized longitudinal command [-1.0, 1.0]
    double brake{0.0};               ///< Normalized braking effort [0.0, 1.0]
    double targetSteeringAngle{0.0}; ///< Desired front steering angle [rad]
};

} // namespace autosimx::vehicle
