#pragma once

#include "autosimx/vehicle/VehicleState.hpp"

#include <cstddef>
#include <numbers>

namespace autosimx::core {

/**
 * @brief Operating mode of the simulation engine.
 */
enum class Mode {
    Manual,
    Autonomous
};

/**
 * @brief Configuration parameters for the simulation engine in SI units.
 */
struct SimulationConfig {
    double timeStep{0.02};            ///< Fixed simulation timestep [s] (50 Hz default)
    double maxAccumulatedTime{0.25};  ///< Clamp on real elapsed dt per frame [s]

    double maxSpeed{25.0};            ///< Maximum forward speed [m/s]
    double maxReverseSpeed{5.0};      ///< Maximum reverse speed magnitude [m/s]
    double maxAcceleration{4.5};      ///< Maximum forward/reverse acceleration [m/s^2]
    double maxDeceleration{9.0};      ///< Maximum braking deceleration [m/s^2]
    double rollingDeceleration{0.8};  ///< Passive coasting deceleration [m/s^2]

    double maxSteeringAngle{0.60};    ///< Maximum steering angle magnitude [rad]
    double maxSteeringRate{2.0};      ///< Maximum steering angular rate [rad/s]

    double wheelbase{2.7};            ///< Distance between front and rear axles [m]
    double vehicleLength{4.5};        ///< Overall vehicle body length [m]
    double vehicleWidth{1.9};         ///< Overall vehicle body width [m]

    // Autonomous navigation parameters
    double cruiseSpeed{10.0};         ///< Nominal autonomous cruising speed [m/s]
    double minLookAhead{3.2};         ///< Pure Pursuit minimum look-ahead [m]
    double maxLookAhead{14.0};        ///< Pure Pursuit maximum look-ahead [m]
    double lookAheadGain{0.45};       ///< Pure Pursuit speed-proportional gain [s]
    double goalTolerance{1.5};        ///< Position tolerance to declare destination reached [m]
    double stopSpeedTolerance{0.15};  ///< Speed tolerance for stopped at destination [m/s]

    // Perception, safety, and local obstacle-avoidance parameters
    double sensorMaxRange{35.0};                           ///< Virtual sensor max range [m]
    double sensorFieldOfView{2.0 * std::numbers::pi / 3.0}; ///< Virtual sensor FOV [rad]
    std::size_t sensorRayCount{61};                        ///< Virtual sensor ray count
    double dwaActivationDistance{22.0};                    ///< Obstacle range to trigger DWA [m]
    double safetyMargin{0.40};                             ///< Minimum OBB clearance [m]
    double roadCorridorHalfWidth{4.6};                     ///< Max lateral deviation from route [m]
    bool emergencyBrakingEnabled{true};                    ///< Enables AEB override
    bool continuousLoop{false};                            ///< Auto-replan new destination on arrival

    vehicle::VehicleState initialVehicleState{}; ///< Starting vehicle state

    /**
     * @brief Validates that physical and timing bounds are strictly positive and consistent.
     */
    [[nodiscard]] constexpr bool isValid() const noexcept {
        return timeStep > 0.0 &&
               maxAccumulatedTime >= timeStep &&
               maxSpeed > 0.0 &&
               maxReverseSpeed >= 0.0 &&
               maxAcceleration > 0.0 &&
               maxDeceleration > 0.0 &&
               rollingDeceleration >= 0.0 &&
               maxSteeringAngle > 0.0 &&
               maxSteeringRate > 0.0 &&
               wheelbase > 0.0 &&
               vehicleLength > 0.0 &&
               vehicleWidth > 0.0 &&
               cruiseSpeed > 0.0 &&
               minLookAhead > 0.0 &&
               maxLookAhead >= minLookAhead &&
               lookAheadGain >= 0.0 &&
               goalTolerance > 0.0 &&
               stopSpeedTolerance > 0.0 &&
               sensorMaxRange > 0.0 &&
               sensorFieldOfView > 0.0 &&
               sensorRayCount >= 3 &&
               dwaActivationDistance > 0.0 &&
               safetyMargin >= 0.0 &&
               roadCorridorHalfWidth > 0.0;
    }
};

} // namespace autosimx::core
