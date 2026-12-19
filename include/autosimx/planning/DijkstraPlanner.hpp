#pragma once

#include "autosimx/planning/AStarPlanner.hpp"
#include "autosimx/world/RoadGraph.hpp"

namespace autosimx::planning {

/**
 * @brief Global shortest-path route planner using Dijkstra's algorithm (zero heuristic).
 *
 * Guarantees optimal shortest path on non-negative edge weights and records exact
 * node expansions and runtime for direct benchmarking against AStarPlanner.
 */
class DijkstraPlanner {
public:
    /**
     * @brief Finds the shortest directed route from `start` to `goal` in `graph`.
     */
    [[nodiscard]] RouteResult plan(const world::RoadGraph& graph,
                                   world::NodeId start,
                                   world::NodeId goal) const;
};

} // namespace autosimx::planning
