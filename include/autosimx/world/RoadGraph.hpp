#pragma once

#include "autosimx/world/StaticObstacle.hpp"
#include "autosimx/world/TrafficLight.hpp"
#include "autosimx/world/Vec2.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace autosimx::world {

using NodeId = std::size_t;
inline constexpr NodeId kInvalidNodeId = std::numeric_limits<NodeId>::max();

/**
 * @brief Directed waypoint / intersection node in the road network.
 */
struct RoadNode {
    NodeId id{0};
    std::string name{};
    Vec2 position{};
};

/**
 * @brief Directed road segment connecting two nodes.
 */
struct RoadEdge {
    NodeId from{0};
    NodeId to{0};
    double length{0.0};      ///< Euclidean segment length [m]
    double speedLimit{12.0}; ///< Recommended speed limit [m/s]
};

/**
 * @brief Directed road network graph with named intersection nodes and static obstacles.
 */
class RoadGraph {
public:
    RoadGraph() = default;

    /**
     * @brief Adds a new node and returns its sequential NodeId.
     */
    NodeId addNode(std::string name, double x, double y);

    /**
     * @brief Adds a directed edge from `from` to `to`.
     * @return false if either node is invalid, `from == to`, speedLimit <= 0, or edge already exists.
     */
    bool addDirectedEdge(NodeId from, NodeId to, double speedLimit = 12.0);

    /**
     * @brief Adds directed edges in both directions between `a` and `b`.
     */
    bool addBidirectionalEdge(NodeId a, NodeId b, double speedLimit = 12.0);

    /**
     * @brief Adds a static obstacle to the world and returns its assigned obstacle ID.
     */
    std::uint64_t addStaticObstacle(const StaticObstacle& obstacle);

    /**
     * @brief Removes all static obstacles from the world.
     */
    void clearStaticObstacles() noexcept;

    /**
     * @brief Populates static obstacles according to a built-in test preset.
     */
    void applyObstaclePreset(ObstaclePreset preset);

    /**
     * @brief Adds a traffic signal to the world and returns its assigned ID.
     */
    std::uint64_t addTrafficLight(TrafficLightConfig lightConfig);

    /**
     * @brief Removes all traffic signals from the world.
     */
    void clearTrafficLights() noexcept;

    [[nodiscard]] bool hasNode(NodeId id) const noexcept;
    [[nodiscard]] bool hasEdge(NodeId from, NodeId to) const noexcept;

    [[nodiscard]] const RoadNode& node(NodeId id) const;
    [[nodiscard]] const std::vector<RoadNode>& nodes() const noexcept;
    [[nodiscard]] const std::vector<RoadEdge>& edgesFrom(NodeId id) const;
    [[nodiscard]] std::size_t nodeCount() const noexcept;
    [[nodiscard]] const std::vector<StaticObstacle>& staticObstacles() const noexcept;
    [[nodiscard]] const std::vector<TrafficLight>& trafficLights() const noexcept;
    [[nodiscard]] std::vector<TrafficLight>& trafficLightsMutable() noexcept;

    /**
     * @brief Builds the default multi-road urban intersection network.
     */
    [[nodiscard]] static RoadGraph createDefaultNetwork();

private:
    std::vector<RoadNode> nodes_{};
    std::vector<std::vector<RoadEdge>> adjacency_{};
    std::vector<StaticObstacle> staticObstacles_{};
    std::vector<TrafficLight> trafficLights_{};
    std::uint64_t nextObstacleId_{1};
    std::uint64_t nextLightId_{1};
};

} // namespace autosimx::world
