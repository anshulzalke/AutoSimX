#include "autosimx/world/RoadGraph.hpp"
#include "autosimx/world/StaticObstacle.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace autosimx::world {

NodeId RoadGraph::addNode(std::string name, double x, double y) {
    const NodeId id = nodes_.size();
    nodes_.push_back(RoadNode{
        .id = id,
        .name = std::move(name),
        .position = Vec2{x, y}
    });
    adjacency_.emplace_back();
    return id;
}

bool RoadGraph::addDirectedEdge(NodeId from, NodeId to, double speedLimit) {
    if (!hasNode(from) || !hasNode(to) || from == to || speedLimit <= 0.0) {
        return false;
    }
    if (hasEdge(from, to)) {
        return false;
    }

    const Vec2& p0 = nodes_[from].position;
    const Vec2& p1 = nodes_[to].position;
    const double length = std::hypot(p1.x - p0.x, p1.y - p0.y);

    adjacency_[from].push_back(RoadEdge{
        .from = from,
        .to = to,
        .length = length,
        .speedLimit = speedLimit
    });
    return true;
}

bool RoadGraph::addBidirectionalEdge(NodeId a, NodeId b, double speedLimit) {
    if (!hasNode(a) || !hasNode(b) || a == b || speedLimit <= 0.0) {
        return false;
    }
    if (hasEdge(a, b) || hasEdge(b, a)) {
        return false;
    }
    return addDirectedEdge(a, b, speedLimit) && addDirectedEdge(b, a, speedLimit);
}

std::uint64_t RoadGraph::addStaticObstacle(const StaticObstacle& obstacle) {
    StaticObstacle stored = obstacle;
    stored.id = nextObstacleId_++;
    if (stored.label.empty()) {
        stored.label = "Obs-" + std::to_string(stored.id);
    }
    staticObstacles_.push_back(std::move(stored));
    return staticObstacles_.back().id;
}

void RoadGraph::clearStaticObstacles() noexcept {
    staticObstacles_.clear();
}

void RoadGraph::applyObstaclePreset(ObstaclePreset preset) {
    clearStaticObstacles();

    switch (preset) {
    case ObstaclePreset::None:
        break;

    case ObstaclePreset::PartialBlockage: {
        // Obstacle partially blocking N1 (0,0) -> N6 (60,50) centerline, leaving left clearance
        const double diagAngle = std::atan2(50.0, 60.0);
        const double nx = -std::sin(diagAngle);
        const double ny =  std::cos(diagAngle);
        addStaticObstacle(StaticObstacle{
            .position = Vec2{24.0 - 0.6 * nx, 20.0 - 0.6 * ny},
            .length = 3.2,
            .width = 2.0,
            .heading = diagAngle,
            .label = "Parked Van (Diag)"
        });
        // Obstacle partially blocking N1 (0,0) -> N2 (60,0)
        addStaticObstacle(StaticObstacle{
            .position = Vec2{28.0, -0.5},
            .length = 3.2,
            .width = 2.0,
            .heading = 0.0,
            .label = "Work Zone (East Ave)"
        });
        break;
    }

    case ObstaclePreset::BlockedRoad: {
        // Full roadblock across N1 -> N6 and N1 -> N2 to test SafeStop
        const double diagAngle = std::atan2(50.0, 60.0);
        addStaticObstacle(StaticObstacle{
            .position = Vec2{27.0, 22.5},
            .length = 2.2,
            .width = 11.5,
            .heading = diagAngle,
            .label = "Roadblock (Diag)"
        });
        addStaticObstacle(StaticObstacle{
            .position = Vec2{28.0, 0.0},
            .length = 2.2,
            .width = 11.5,
            .heading = 0.0,
            .label = "Roadblock (East Ave)"
        });
        break;
    }
    }
}

bool RoadGraph::hasNode(NodeId id) const noexcept {
    return id < nodes_.size();
}

bool RoadGraph::hasEdge(NodeId from, NodeId to) const noexcept {
    if (!hasNode(from) || !hasNode(to)) {
        return false;
    }
    const auto& edges = adjacency_[from];
    return std::any_of(edges.begin(), edges.end(), [to](const RoadEdge& e) {
        return e.to == to;
    });
}

const RoadNode& RoadGraph::node(NodeId id) const {
    if (!hasNode(id)) {
        throw std::out_of_range("RoadGraph::node: invalid NodeId");
    }
    return nodes_[id];
}

const std::vector<RoadNode>& RoadGraph::nodes() const noexcept {
    return nodes_;
}

const std::vector<RoadEdge>& RoadGraph::edgesFrom(NodeId id) const {
    if (!hasNode(id)) {
        throw std::out_of_range("RoadGraph::edgesFrom: invalid NodeId");
    }
    return adjacency_[id];
}

std::size_t RoadGraph::nodeCount() const noexcept {
    return nodes_.size();
}

const std::vector<StaticObstacle>& RoadGraph::staticObstacles() const noexcept {
    return staticObstacles_;
}

std::uint64_t RoadGraph::addTrafficLight(TrafficLightConfig lightConfig) {
    lightConfig.id = nextLightId_++;
    if (lightConfig.label.empty()) {
        lightConfig.label = "TL-" + std::to_string(lightConfig.id);
    }
    trafficLights_.emplace_back(std::move(lightConfig));
    return trafficLights_.back().config().id;
}

void RoadGraph::clearTrafficLights() noexcept {
    trafficLights_.clear();
}

const std::vector<TrafficLight>& RoadGraph::trafficLights() const noexcept {
    return trafficLights_;
}

std::vector<TrafficLight>& RoadGraph::trafficLightsMutable() noexcept {
    return trafficLights_;
}

RoadGraph RoadGraph::createDefaultNetwork() {
    RoadGraph graph;

    // Row y = 0 (Main Avenue)
    const NodeId n0  = graph.addNode("N0: West Gate",      -60.0,   0.0);
    const NodeId n1  = graph.addNode("N1: Central Origin",   0.0,   0.0);
    const NodeId n2  = graph.addNode("N2: East Plaza",      60.0,   0.0);
    const NodeId n3  = graph.addNode("N3: Terminal East",  120.0,   0.0);

    // Row y = +50 (North Corridor)
    const NodeId n4  = graph.addNode("N4: North-West",     -60.0,  50.0);
    const NodeId n5  = graph.addNode("N5: North Central",    0.0,  50.0);
    const NodeId n6  = graph.addNode("N6: North-East",      60.0,  50.0);
    const NodeId n7  = graph.addNode("N7: Tech Campus",    120.0,  50.0);

    // Row y = -50 (South Corridor)
    const NodeId n8  = graph.addNode("N8: South-West",     -60.0, -50.0);
    const NodeId n9  = graph.addNode("N9: South Central",    0.0, -50.0);
    const NodeId n10 = graph.addNode("N10: South-East",     60.0, -50.0);

    // One-way entry ramp (valid start node, unreachable as destination from main grid)
    const NodeId n11 = graph.addNode("N11: Entry Ramp (One-Way)", 120.0, -50.0);

    // East-West avenues
    graph.addBidirectionalEdge(n0, n1, 13.0);
    graph.addBidirectionalEdge(n1, n2, 13.0);
    graph.addBidirectionalEdge(n2, n3, 13.0);

    graph.addBidirectionalEdge(n4, n5, 11.0);
    graph.addBidirectionalEdge(n5, n6, 11.0);
    graph.addBidirectionalEdge(n6, n7, 11.0);

    graph.addBidirectionalEdge(n8, n9, 11.0);
    graph.addBidirectionalEdge(n9, n10, 11.0);

    // North-South cross streets
    graph.addBidirectionalEdge(n4, n0, 10.0);
    graph.addBidirectionalEdge(n0, n8, 10.0);

    graph.addBidirectionalEdge(n5, n1, 10.0);
    graph.addBidirectionalEdge(n1, n9, 10.0);

    graph.addBidirectionalEdge(n6, n2, 10.0);
    graph.addBidirectionalEdge(n2, n10, 10.0);

    graph.addBidirectionalEdge(n7, n3, 10.0);

    // Express diagonal connector (N1 <-> N6)
    graph.addBidirectionalEdge(n1, n6, 14.0);

    // One-way exit from N11 into N3
    graph.addDirectedEdge(n11, n3, 10.0);

    return graph;
}

} // namespace autosimx::world
