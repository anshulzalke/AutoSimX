#pragma once

#include "autosimx/perception/VirtualSensor.hpp"
#include "autosimx/physics/KinematicBicycleModel.hpp"
#include "autosimx/vehicle/VehicleState.hpp"
#include "autosimx/world/Vec2.hpp"

#include <cstddef>
#include <vector>

namespace autosimx::planning {

/**
 * @brief Configuration for the deterministic Dynamic Window Approach (DWA) local planner.
 */
struct DWAConfig {
    double predictionHorizon{2.4};   ///< Rollout horizon [s]
    double simulationStep{0.10};     ///< Rollout integration step [s]
    double controlWindowDt{0.35};    ///< Dynamic window reachability interval [s]

    std::size_t velocitySamples{6};  ///< Deterministic speed grid samples
    std::size_t steeringSamples{17}; ///< Deterministic steering grid samples

    double vehicleLength{4.5};       ///< Ego vehicle length [m]
    double vehicleWidth{1.9};        ///< Ego vehicle width [m]
    double safetyMargin{0.40};       ///< Minimum OBB-to-OBB clearance [m]
    double clearanceCap{4.0};        ///< Clearance normalization cap [m]
    double maxCorridorDeviation{4.6}; ///< Max lateral offset from reference path when provided [m]

    double weightGoal{1.25};         ///< Weight for progress toward local goal
    double weightHeading{0.75};      ///< Weight for final heading alignment toward goal
    double weightClearance{0.95};    ///< Weight for obstacle clearance
    double weightVelocity{0.45};     ///< Weight for maintaining target speed
    double weightSmoothness{0.25};   ///< Penalty weight for abrupt speed/steer changes

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return predictionHorizon > 0.0 &&
               simulationStep > 0.0 &&
               predictionHorizon >= simulationStep &&
               controlWindowDt > 0.0 &&
               velocitySamples >= 1 &&
               steeringSamples >= 3 &&
               vehicleLength > 0.0 &&
               vehicleWidth > 0.0 &&
               safetyMargin >= 0.0 &&
               clearanceCap > 0.0;
    }
};

/**
 * @brief Result returned by a DWA local planning cycle.
 */
struct DWAResult {
    enum class Status {
        Ok,
        SafeStop
    };

    Status status{Status::SafeStop};
    double targetSpeed{0.0};
    double targetSteeringAngle{0.0};
    double minPredictedClearance{0.0};
    std::vector<world::Vec2> bestTrajectory{};
    std::size_t evaluatedCandidates{0};
    std::size_t safeCandidates{0};
};

/**
 * @brief Deterministic Dynamic Window Approach local obstacle-avoidance planner.
 *
 * Evaluates (v, steering) candidates using KinematicBicycleModel rollouts, rejects
 * colliding or unsafe trajectories via SAT OBB clearance checks, and explicitly
 * reports SafeStop if no collision-free trajectory exists.
 */
class DWAPlanner {
public:
    explicit DWAPlanner(DWAConfig config = {});

    [[nodiscard]] DWAResult plan(const vehicle::VehicleState& state,
                                 const world::Vec2& localGoal,
                                 double desiredSpeed,
                                 const physics::BicycleParameters& vehicleParams,
                                 const std::vector<perception::DetectedObstacle>& obstacles,
                                 const std::vector<world::Vec2>& referencePath = {}) const;

    [[nodiscard]] const DWAConfig& config() const noexcept;

private:
    DWAConfig config_;
};

} // namespace autosimx::planning
