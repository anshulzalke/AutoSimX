#pragma once

#include "autosimx/perception/VirtualSensor.hpp"
#include "autosimx/vehicle/VehicleState.hpp"
#include "autosimx/world/StaticObstacle.hpp"
#include "autosimx/world/Vec2.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace autosimx::safety {

/**
 * @brief 2D Oriented Bounding Box (OBB) in SI meters.
 */
struct OrientedBox {
    world::Vec2 center{};
    double halfLength{0.0};
    double halfWidth{0.0};
    double heading{0.0};

    [[nodiscard]] std::array<world::Vec2, 4> corners() const noexcept;

    [[nodiscard]] static OrientedBox fromVehicleState(const vehicle::VehicleState& state,
                                                      double length,
                                                      double width) noexcept;

    [[nodiscard]] static OrientedBox fromObstacle(const world::StaticObstacle& obstacle) noexcept;

    [[nodiscard]] static OrientedBox fromDetectedObstacle(const perception::DetectedObstacle& obstacle) noexcept;
};

/**
 * @brief Safety thresholds for collision and emergency braking evaluation.
 */
struct SafetyConfig {
    double minClearance{0.35};            ///< Minimum safe clearance [m]
    double emergencyStopBuffer{1.4};      ///< Extra forward safety buffer beyond stopping distance [m]
    double aebDecelerationFactor{0.75};   ///< Assumed deceleration fraction for stopping-distance check
    double forwardCorridorPadding{0.25};  ///< Lateral padding on ego width for AEB corridor [m]

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return minClearance >= 0.0 &&
               emergencyStopBuffer >= 0.0 &&
               aebDecelerationFactor > 0.0 &&
               aebDecelerationFactor <= 1.0 &&
               forwardCorridorPadding >= 0.0;
    }
};

/**
 * @brief Outcome of a safety & collision evaluation step.
 */
struct SafetyAssessment {
    bool colliding{false};
    bool emergencyBrakeRequired{false};
    double minObstacleDistance{0.0};
    bool hasObstacleDistance{false};
    std::uint64_t criticalObstacleId{0};
};

/**
 * @brief Exact 2D SAT-based OBB collision detector and AEB evaluator.
 */
class CollisionDetector {
public:
    explicit CollisionDetector(SafetyConfig config = {});

    /**
     * @brief Separates or detects overlap between two OBBs using Separating Axis Theorem (SAT).
     */
    [[nodiscard]] static bool intersects(const OrientedBox& a, const OrientedBox& b) noexcept;

    /**
     * @brief Exact minimum Euclidean distance between two OBBs (0.0 if overlapping).
     */
    [[nodiscard]] static double distanceBetween(const OrientedBox& a, const OrientedBox& b) noexcept;

    /**
     * @brief Evaluates vehicle-to-obstacle collisions and forward emergency braking trigger.
     */
    [[nodiscard]] SafetyAssessment evaluate(const vehicle::VehicleState& egoState,
                                            double vehicleLength,
                                            double vehicleWidth,
                                            double maxDeceleration,
                                            const std::vector<world::StaticObstacle>& worldObstacles,
                                            const std::vector<perception::DetectedObstacle>& sensedObstacles) const noexcept;

    [[nodiscard]] const SafetyConfig& config() const noexcept;

private:
    SafetyConfig config_;
};

} // namespace autosimx::safety
