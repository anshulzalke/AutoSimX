#pragma once

#include "autosimx/world/RoadGraph.hpp"

#include <string>
#include <vector>

namespace autosimx::planning {

/**
 * @brief Result returned by global route planning.
 */
struct RouteResult {
    bool found{false};
    std::vector<world::NodeId> nodeIds{};
    std::vector<world::Vec2> waypoints{};
    double totalDistance{0.0};     ///< Total path length [m]
    std::size_t nodesExpanded{0};  ///< Number of graph nodes popped/settled
    double planningTimeUs{0.0};    ///< Measured wall-clock runtime [microseconds]
    std::string errorMessage{};
};

/**
 * @brief Global shortest-path route planner using A* with an admissible Euclidean heuristic.
 */
class AStarPlanner {
public:
    /**
     * @brief Finds the shortest directed route from `start` to `goal` in `graph`.
     */
    [[nodiscard]] RouteResult plan(const world::RoadGraph& graph,
                                   world::NodeId start,
                                   world::NodeId goal) const;
};

} // namespace autosimx::planning
