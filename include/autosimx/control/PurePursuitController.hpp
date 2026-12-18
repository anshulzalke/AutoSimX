#pragma once

#include "autosimx/vehicle/VehicleState.hpp"
#include "autosimx/world/RoadGraph.hpp"

#include <cstddef>
#include <vector>

namespace autosimx::control {

/**
 * @brief Tuning and physical bounds for Pure Pursuit lateral path tracking (SI units).
 */
struct PurePursuitConfig {
    double wheelbase{2.7};        ///< Vehicle wheelbase [m]
    double minLookAhead{4.0};     ///< Minimum look-ahead floor [m]
    double maxLookAhead{16.0};    ///< Maximum look-ahead ceiling [m]
    double lookAheadGain{0.7};    ///< Speed-proportional gain [s]
    double maxSteeringAngle{0.60}; ///< Steering clamp [rad]

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return wheelbase > 0.0 &&
               minLookAhead > 0.0 &&
               maxLookAhead >= minLookAhead &&
               lookAheadGain >= 0.0 &&
               maxSteeringAngle > 0.0;
    }
};

/**
 * @brief Output of a Pure Pursuit lateral control update.
 */
struct PurePursuitOutput {
    double steeringAngle{0.0};    ///< Clamped front wheel steering angle [rad]
    world::Vec2 lookAheadPoint{}; ///< Selected target point on path [m]
    bool hasTarget{false};
};

/**
 * @brief Pure Pursuit geometric path-tracking controller.
 */
class PurePursuitController {
public:
    /**
     * @brief Constructs controller with validated configuration.
     * @throws std::invalid_argument if config.isValid() is false.
     */
    explicit PurePursuitController(PurePursuitConfig config = {});

    /**
     * @brief Resets monotonic progress tracking for a new route.
     */
    void reset() noexcept;

    /**
     * @brief Computes clamped steering angle and look-ahead point for the given path.
     */
    [[nodiscard]] PurePursuitOutput compute(const vehicle::VehicleState& state,
                                            const std::vector<world::Vec2>& path);

    [[nodiscard]] const PurePursuitConfig& config() const noexcept;
    [[nodiscard]] std::size_t closestSegmentIndex() const noexcept { return lastClosestSegment_; }

private:
    PurePursuitConfig config_;
    std::size_t lastClosestSegment_{0};
};

} // namespace autosimx::control
