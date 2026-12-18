#pragma once

#include "autosimx/world/Vec2.hpp"

#include <cmath>
#include <cstdint>
#include <string>

namespace autosimx::world {

/**
 * @brief Static rectangular obstacle in the 2D simulation world (SI units).
 */
struct StaticObstacle {
    std::uint64_t id{0};
    Vec2 position{};       ///< Obstacle center in world coordinates [m]
    double length{2.5};    ///< Extent along obstacle local +X axis [m]
    double width{1.8};     ///< Extent along obstacle local +Y axis [m]
    double heading{0.0};   ///< Orientation [rad], CCW positive
    std::string label{};

    /**
     * @brief Bounding circle radius enclosing the oriented rectangle [m].
     */
    [[nodiscard]] double boundingRadius() const noexcept {
        return 0.5 * std::hypot(length, width);
    }
};

/**
 * @brief Built-in obstacle layout presets for testing avoidance and SafeStop.
 */
enum class ObstaclePreset {
    None,
    PartialBlockage,
    BlockedRoad
};

} // namespace autosimx::world
