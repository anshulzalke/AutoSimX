#pragma once

#include "autosimx/world/Vec2.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>

namespace autosimx::world {

/**
 * @brief Semantic classification of a static or dynamic obstacle.
 */
enum class ObstacleType {
    Generic,
    Vehicle,
    Tree,
    Rock,
    Pedestrian,
    Roadblock
};

[[nodiscard]] inline constexpr const char* obstacleTypeToString(ObstacleType type) noexcept {
    switch (type) {
    case ObstacleType::Generic:    return "generic";
    case ObstacleType::Vehicle:    return "vehicle";
    case ObstacleType::Tree:       return "tree";
    case ObstacleType::Rock:       return "rock";
    case ObstacleType::Pedestrian: return "pedestrian";
    case ObstacleType::Roadblock:  return "roadblock";
    }
    return "generic";
}

[[nodiscard]] inline ObstacleType parseObstacleType(const std::string& raw) noexcept {
    std::string s = raw;
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (s == "vehicle" || s == "car" || s == "tractor") return ObstacleType::Vehicle;
    if (s == "tree") return ObstacleType::Tree;
    if (s == "rock" || s == "boulder") return ObstacleType::Rock;
    if (s == "pedestrian" || s == "person") return ObstacleType::Pedestrian;
    if (s == "roadblock" || s == "barrier") return ObstacleType::Roadblock;
    return ObstacleType::Generic;
}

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
    ObstacleType type{ObstacleType::Generic};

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
