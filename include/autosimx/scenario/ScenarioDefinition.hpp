#pragma once

#include "autosimx/core/SimulationConfig.hpp"
#include "autosimx/traffic/TrafficVehicle.hpp"
#include "autosimx/vehicle/VehicleState.hpp"
#include "autosimx/world/RoadGraph.hpp"
#include "autosimx/world/StaticObstacle.hpp"
#include "autosimx/world/TrafficLight.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace autosimx::scenario {

/**
 * @brief Ego vehicle setup parsed from a scenario definition.
 */
struct EgoScenarioConfig {
    std::string label{"Ego-Red"};
    std::optional<world::NodeId> startNode{};
    std::optional<world::NodeId> goalNode{};
    std::vector<world::Vec2> waypoints{};
    std::optional<vehicle::VehicleState> initialState{};
    double cruiseSpeed{10.0};
};

/**
 * @brief Complete validated scenario configuration loaded from JSON.
 */
struct ScenarioDefinition {
    std::string name{};
    std::string description{};
    std::string sourcePath{};
    std::uint32_t seed{42};
    double timeStep{0.02};
    core::Mode initialMode{core::Mode::Autonomous};
    bool emergencyBrakingEnabled{true};
    bool continuousLoop{false};

    EgoScenarioConfig ego{};
    std::vector<EgoScenarioConfig> secondaryEgos{};
    std::vector<world::StaticObstacle> staticObstacles{};
    std::vector<world::TrafficLightConfig> trafficLights{};
    std::vector<traffic::TrafficVehicleConfig> trafficVehicles{};
};

} // namespace autosimx::scenario
