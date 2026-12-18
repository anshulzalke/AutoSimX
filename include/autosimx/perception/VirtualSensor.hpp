#pragma once

#include "autosimx/vehicle/VehicleState.hpp"
#include "autosimx/world/StaticObstacle.hpp"
#include "autosimx/world/Vec2.hpp"

#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

namespace autosimx::perception {

/**
 * @brief Configuration for the simulated 2D range/FOV perception sensor.
 *
 * NOTE: All readings produced by VirtualSensor are deterministic geometric
 * simulations computed from world state — NOT real hardware sensor data.
 */
struct VirtualSensorConfig {
    double maxRange{35.0};                          ///< Maximum sensing distance [m]
    double fieldOfView{2.0 * std::numbers::pi / 3.0}; ///< Total horizontal FOV [rad] (120 deg default)
    std::size_t rayCount{61};                       ///< Number of angular rays across FOV

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return maxRange > 0.0 &&
               fieldOfView > 0.0 &&
               fieldOfView <= 2.0 * std::numbers::pi + 1e-9 &&
               rayCount >= 3;
    }
};

/**
 * @brief Single ray sample emitted by the simulated range sensor.
 */
struct SensorRayHit {
    double angleLocal{0.0};    ///< Ray angle relative to ego heading [rad]
    double distance{0.0};      ///< Measured range [m] (maxRange if no hit)
    world::Vec2 hitPoint{};    ///< World-frame endpoint [m]
    bool hit{false};           ///< True if ray intersected an obstacle within maxRange
    std::uint64_t obstacleId{0};
};

/**
 * @brief Simulated obstacle observation reported within the sensor's FOV and range.
 */
struct DetectedObstacle {
    std::uint64_t obstacleId{0};
    world::Vec2 center{};
    double length{0.0};
    double width{0.0};
    double heading{0.0};
    double distance{0.0};     ///< Nearest detected range from ego origin [m]
    double bearingLocal{0.0}; ///< Bearing relative to ego heading [rad]
    bool isVehicle{false};
};

/**
 * @brief Combined simulated scan output for one simulation step.
 */
struct SensorScan {
    std::vector<SensorRayHit> rays{};
    std::vector<DetectedObstacle> detectedObstacles{};
};

/**
 * @brief Deterministic 2D virtual LiDAR/radar perception module.
 *
 * Computes simulated ray-OBB intersections from world geometry only.
 */
class VirtualSensor {
public:
    /**
     * @brief Constructs the virtual sensor with validated configuration.
     * @throws std::invalid_argument if config.isValid() is false.
     */
    explicit VirtualSensor(VirtualSensorConfig config = {});

    /**
     * @brief Performs a simulated scan from `egoState` against static obstacles and other vehicles.
     */
    [[nodiscard]] SensorScan scan(const vehicle::VehicleState& egoState,
                                  const std::vector<world::StaticObstacle>& staticObstacles,
                                  const std::vector<vehicle::VehicleState>& otherVehicles = {},
                                  double otherVehicleLength = 4.5,
                                  double otherVehicleWidth = 1.9) const;

    [[nodiscard]] const VirtualSensorConfig& config() const noexcept;

private:
    VirtualSensorConfig config_;
};

} // namespace autosimx::perception
