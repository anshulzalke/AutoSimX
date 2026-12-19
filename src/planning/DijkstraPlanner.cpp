#include "autosimx/planning/DijkstraPlanner.hpp"

#include <algorithm>
#include <chrono>
#include <limits>
#include <queue>
#include <vector>

namespace autosimx::planning {

namespace {

struct DijkstraEntry {
    double dist{0.0};
    world::NodeId nodeId{0};

    bool operator>(const DijkstraEntry& other) const noexcept {
        return dist > other.dist;
    }
};

} // namespace

RouteResult DijkstraPlanner::plan(const world::RoadGraph& graph,
                                  world::NodeId start,
                                  world::NodeId goal) const {
    const auto tStart = std::chrono::steady_clock::now();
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
        result.nodesExpanded = 1;
        const auto tEnd = std::chrono::steady_clock::now();
        result.planningTimeUs = std::chrono::duration<double, std::micro>(tEnd - tStart).count();
        return result;
    }

    const std::size_t n = graph.nodeCount();
    constexpr double kInf = std::numeric_limits<double>::infinity();

    std::vector<double> dist(n, kInf);
    std::vector<world::NodeId> cameFrom(n, world::kInvalidNodeId);
    std::vector<bool> settled(n, false);

    std::priority_queue<DijkstraEntry, std::vector<DijkstraEntry>, std::greater<DijkstraEntry>> pq;
    dist[start] = 0.0;
    pq.push(DijkstraEntry{.dist = 0.0, .nodeId = start});

    while (!pq.empty()) {
        const DijkstraEntry current = pq.top();
        pq.pop();

        if (settled[current.nodeId]) {
            continue;
        }
        settled[current.nodeId] = true;
        ++result.nodesExpanded;

        if (current.nodeId == goal) {
            std::vector<world::NodeId> path;
            for (world::NodeId cursor = goal; cursor != world::kInvalidNodeId; cursor = cameFrom[cursor]) {
                path.push_back(cursor);
            }
            std::reverse(path.begin(), path.end());

            result.found = true;
            result.totalDistance = dist[goal];
            result.nodeIds = std::move(path);
            result.waypoints.reserve(result.nodeIds.size());
            for (world::NodeId id : result.nodeIds) {
                result.waypoints.push_back(graph.node(id).position);
            }
            const auto tEnd = std::chrono::steady_clock::now();
            result.planningTimeUs = std::chrono::duration<double, std::micro>(tEnd - tStart).count();
            return result;
        }

        for (const auto& edge : graph.edgesFrom(current.nodeId)) {
            if (settled[edge.to]) {
                continue;
            }
            const double alt = dist[current.nodeId] + edge.length;
            if (alt < dist[edge.to]) {
                dist[edge.to] = alt;
                cameFrom[edge.to] = current.nodeId;
                pq.push(DijkstraEntry{.dist = alt, .nodeId = edge.to});
            }
        }
    }

    result.errorMessage = "Destination is unreachable from the selected start node.";
    const auto tEnd = std::chrono::steady_clock::now();
    result.planningTimeUs = std::chrono::duration<double, std::micro>(tEnd - tStart).count();
    return result;
}

} // namespace autosimx::planning
