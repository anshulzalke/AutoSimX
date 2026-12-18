#include "autosimx/planning/AStarPlanner.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <vector>

namespace autosimx::planning {

namespace {

struct QueueEntry {
    double fScore{0.0};
    double gScore{0.0};
    world::NodeId nodeId{0};

    bool operator>(const QueueEntry& other) const noexcept {
        return fScore > other.fScore;
    }
};

double euclideanDistance(const world::Vec2& a, const world::Vec2& b) noexcept {
    return std::hypot(b.x - a.x, b.y - a.y);
}

} // namespace

RouteResult AStarPlanner::plan(const world::RoadGraph& graph,
                               world::NodeId start,
                               world::NodeId goal) const {
    RouteResult result{};

    if (!graph.hasNode(start) || !graph.hasNode(goal)) {
        result.errorMessage = "Invalid start or destination node selected.";
        return result;
    }

    if (start == goal) {
        result.found = true;
        result.nodeIds = {start};
        result.waypoints = {graph.node(start).position};
        result.totalDistance = 0.0;
        return result;
    }

    const std::size_t n = graph.nodeCount();
    constexpr double kInf = std::numeric_limits<double>::infinity();

    std::vector<double> gScore(n, kInf);
    std::vector<world::NodeId> cameFrom(n, world::kInvalidNodeId);
    std::vector<bool> closed(n, false);

    const world::Vec2 goalPos = graph.node(goal).position;

    std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<QueueEntry>> openSet;
    gScore[start] = 0.0;
    openSet.push(QueueEntry{
        .fScore = euclideanDistance(graph.node(start).position, goalPos),
        .gScore = 0.0,
        .nodeId = start
    });

    while (!openSet.empty()) {
        const QueueEntry current = openSet.top();
        openSet.pop();

        if (closed[current.nodeId]) {
            continue;
        }
        closed[current.nodeId] = true;

        if (current.nodeId == goal) {
            std::vector<world::NodeId> path;
            for (world::NodeId cursor = goal; cursor != world::kInvalidNodeId; cursor = cameFrom[cursor]) {
                path.push_back(cursor);
            }
            std::reverse(path.begin(), path.end());

            result.found = true;
            result.totalDistance = gScore[goal];
            result.nodeIds = std::move(path);
            result.waypoints.reserve(result.nodeIds.size());
            for (world::NodeId id : result.nodeIds) {
                result.waypoints.push_back(graph.node(id).position);
            }
            return result;
        }

        for (const auto& edge : graph.edgesFrom(current.nodeId)) {
            if (closed[edge.to]) {
                continue;
            }
            const double tentativeG = gScore[current.nodeId] + edge.length;
            if (tentativeG < gScore[edge.to]) {
                cameFrom[edge.to] = current.nodeId;
                gScore[edge.to] = tentativeG;
                const double f = tentativeG + euclideanDistance(graph.node(edge.to).position, goalPos);
                openSet.push(QueueEntry{
                    .fScore = f,
                    .gScore = tentativeG,
                    .nodeId = edge.to
                });
            }
        }
    }

    result.errorMessage = "Destination is unreachable from the selected start node.";
    return result;
}

} // namespace autosimx::planning
