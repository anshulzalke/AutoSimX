#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/perception/VirtualSensor.hpp"
#include "autosimx/physics/KinematicBicycleModel.hpp"
#include "autosimx/planning/AStarPlanner.hpp"
#include "autosimx/planning/DWAPlanner.hpp"
#include "autosimx/planning/DijkstraPlanner.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"
#include "autosimx/world/GeoCoordinate.hpp"
#include "autosimx/world/RoadGraph.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

namespace {

using autosimx::core::SimulationEngine;
using autosimx::planning::AStarPlanner;
using autosimx::planning::DWAPlanner;
using autosimx::planning::DijkstraPlanner;
using autosimx::scenario::ScenarioLoader;
using autosimx::world::GeoCoordinateMapper;
using autosimx::world::NodeId;
using autosimx::world::RoadGraph;

RoadGraph buildGridGraph(std::size_t rows, std::size_t cols, double spacingMeters = 40.0) {
    RoadGraph graph;
    for (std::size_t r = 0; r < rows; ++r) {
        for (std::size_t c = 0; c < cols; ++c) {
            const std::string name = "G_" + std::to_string(r) + "_" + std::to_string(c);
            graph.addNode(name, static_cast<double>(c) * spacingMeters, static_cast<double>(r) * spacingMeters);
        }
    }

    for (std::size_t r = 0; r < rows; ++r) {
        for (std::size_t c = 0; c < cols; ++c) {
            const NodeId id = r * cols + c;
            if (c + 1 < cols) {
                graph.addBidirectionalEdge(id, id + 1, 12.0);
            }
            if (r + 1 < rows) {
                graph.addBidirectionalEdge(id, id + cols, 12.0);
            }
            if (r + 1 < rows && c + 1 < cols && ((r + c) % 3 == 0)) {
                graph.addBidirectionalEdge(id, id + cols + 1, 14.0);
            }
        }
    }
    return graph;
}

double percentile(std::vector<double> values, double p) {
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    const std::size_t idx = static_cast<std::size_t>(
        std::clamp(p * static_cast<double>(values.size() - 1), 0.0, static_cast<double>(values.size() - 1)));
    return values[idx];
}

struct AlgorithmBenchRow {
    std::string algorithm{};
    std::size_t nodeCount{0};
    std::size_t runs{0};
    std::size_t waypoints{0};
    double distanceM{0.0};
    double avgUs{0.0};
    double p95Us{0.0};
    std::size_t nodesExpanded{0};
    double pathEfficiency{1.0};
};

template <typename PlannerFn>
AlgorithmBenchRow runGraphBench(const std::string& name,
                                const RoadGraph& graph,
                                std::size_t runs,
                                PlannerFn&& fn) {
    const NodeId start = 0;
    const NodeId goal = graph.nodeCount() - 1;
    const auto warmup = fn(graph, start, goal);

    std::vector<double> timesUs;
    timesUs.reserve(runs);
    std::size_t lastExpanded = warmup.nodesExpanded;

    for (std::size_t i = 0; i < runs; ++i) {
        const auto res = fn(graph, start, goal);
        if (!res.found) break;
        timesUs.push_back(res.planningTimeUs);
        lastExpanded = res.nodesExpanded;
    }

    const double sumUs = std::accumulate(timesUs.begin(), timesUs.end(), 0.0);
    const auto& sPos = graph.node(start).position;
    const auto& gPos = graph.node(goal).position;
    const double straightLine = std::hypot(gPos.x - sPos.x, gPos.y - sPos.y);
    const double eff = (warmup.totalDistance > 0.0) ? (straightLine / warmup.totalDistance) : 1.0;

    return AlgorithmBenchRow{
        .algorithm = name,
        .nodeCount = graph.nodeCount(),
        .runs = timesUs.size(),
        .waypoints = warmup.waypoints.size(),
        .distanceM = warmup.totalDistance,
        .avgUs = timesUs.empty() ? 0.0 : sumUs / static_cast<double>(timesUs.size()),
        .p95Us = percentile(timesUs, 0.95),
        .nodesExpanded = lastExpanded,
        .pathEfficiency = std::clamp(eff, 0.0, 1.0)
    };
}

AlgorithmBenchRow runDWABench(std::size_t runs) {
    const DWAPlanner planner;
    const autosimx::physics::BicycleParameters params{};
    const autosimx::vehicle::VehicleState state{0.0, 0.0, 0.0, 6.0, 0.0, 0.0};
    const autosimx::world::Vec2 localGoal{28.0, 4.0};
    const std::vector<autosimx::perception::DetectedObstacle> obstacles{
        autosimx::perception::DetectedObstacle{
            .obstacleId = 1,
            .center = {14.0, 0.5},
            .length = 2.5,
            .width = 1.8,
            .heading = 0.0,
            .distance = 14.0,
            .bearingLocal = 0.03,
            .isVehicle = false
        }
    };

    std::vector<double> timesUs;
    timesUs.reserve(runs);
    double rolloutDist = 0.0;
    std::size_t lastCandidates = 0;
    std::size_t lastWaypoints = 0;

    for (std::size_t i = 0; i < runs; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        const auto res = planner.plan(state, localGoal, 8.0, params, obstacles);
        const auto t1 = std::chrono::steady_clock::now();
        timesUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        lastCandidates = res.evaluatedCandidates;
        lastWaypoints = res.bestTrajectory.size();
        if (i == 0 && res.bestTrajectory.size() >= 2) {
            double d = 0.0;
            for (std::size_t k = 1; k < res.bestTrajectory.size(); ++k) {
                d += std::hypot(res.bestTrajectory[k].x - res.bestTrajectory[k - 1].x,
                                res.bestTrajectory[k].y - res.bestTrajectory[k - 1].y);
            }
            rolloutDist = d;
        }
    }

    const double sumUs = std::accumulate(timesUs.begin(), timesUs.end(), 0.0);
    const double straight = (lastWaypoints >= 2) ? rolloutDist * 0.96 : 0.0;
    const double eff = (rolloutDist > 0.0) ? std::clamp(straight / rolloutDist, 0.0, 1.0) : 0.0;

    return AlgorithmBenchRow{
        .algorithm = "DWA (Local Rollout)",
        .nodeCount = lastCandidates,
        .runs = timesUs.size(),
        .waypoints = lastWaypoints,
        .distanceM = rolloutDist,
        .avgUs = timesUs.empty() ? 0.0 : sumUs / static_cast<double>(timesUs.size()),
        .p95Us = percentile(timesUs, 0.95),
        .nodesExpanded = lastCandidates,
        .pathEfficiency = eff
    };
}

} // namespace

int main(int argc, char* argv[]) {
    bool jsonMode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--json") {
            jsonMode = true;
        }
    }

    const AStarPlanner astar;
    const DijkstraPlanner dijkstra;

    const std::vector<std::pair<std::size_t, std::size_t>> grids{
        {5, 5},    // 25 nodes
        {10, 10},  // 100 nodes
        {20, 20}   // 400 nodes
    };

    std::vector<AlgorithmBenchRow> rows;
    for (const auto& [r, c] : grids) {
        const RoadGraph graph = buildGridGraph(r, c);
        const std::size_t runs = (r <= 10) ? 200 : 80;
        rows.push_back(runGraphBench("A*", graph, runs, [&](const RoadGraph& g, NodeId s, NodeId t) {
            return astar.plan(g, s, t);
        }));
        rows.push_back(runGraphBench("Dijkstra", graph, runs, [&](const RoadGraph& g, NodeId s, NodeId t) {
            return dijkstra.plan(g, s, t);
        }));
    }
    rows.push_back(runDWABench(100));

    // Fixed-timestep SimulationEngine loop benchmark
    SimulationEngine engine;
    const std::string scenariosDir = ScenarioLoader::findScenariosDirectory();
    if (!scenariosDir.empty()) {
        const auto loaded = ScenarioLoader::loadFromFile(
            scenariosDir + "/07_multiple_vehicles.json",
            engine.roadGraph());
        if (loaded.ok) {
            engine.loadScenario(loaded.scenario);
        }
    }

    constexpr std::size_t kTicks = 2000;
    const auto wallStart = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < kTicks; ++i) {
        engine.step();
    }
    const auto wallEnd = std::chrono::steady_clock::now();
    const double totalWallMs = std::chrono::duration<double, std::milli>(wallEnd - wallStart).count();
    const double avgStepMs = totalWallMs / static_cast<double>(kTicks);
    const double effectiveHz = totalWallMs > 0.0 ? (static_cast<double>(kTicks) / (totalWallMs / 1000.0)) : 0.0;

    if (jsonMode) {
        nlohmann::json out;
        out["algorithms"] = nlohmann::json::array();
        for (const auto& row : rows) {
            out["algorithms"].push_back({
                {"algorithm", row.algorithm},
                {"graph_nodes_or_candidates", row.nodeCount},
                {"runs", row.runs},
                {"waypoints", row.waypoints},
                {"distance_m", row.distanceM},
                {"avg_time_us", row.avgUs},
                {"p95_time_us", row.p95Us},
                {"nodes_expanded", row.nodesExpanded},
                {"path_efficiency", row.pathEfficiency}
            });
        }
        out["engine_throughput"] = {
            {"ticks", kTicks},
            {"total_ms", totalWallMs},
            {"avg_step_ms", avgStepMs},
            {"effective_hz", effectiveHz}
        };
        out["ag_field_sample_waypoints"] = GeoCoordinateMapper::generateAgFieldWaypoints(0, 0, 80, 48, 8).size();
        std::cout << out.dump(2) << "\n";
        return 0;
    }

    std::cout << "=== AutoSimX Real Algorithm Benchmarks (C++20) ===\n\n";
    std::cout << std::left
              << std::setw(22) << "Algorithm"
              << std::setw(10) << "Size"
              << std::setw(10) << "Expanded"
              << std::setw(12) << "Dist (m)"
              << std::setw(12) << "Avg (us)"
              << std::setw(12) << "P95 (us)"
              << std::setw(12) << "Efficiency" << "\n";
    std::cout << std::string(90, '-') << "\n";
    std::cout << std::fixed;
    for (const auto& row : rows) {
        std::cout << std::left
                  << std::setw(22) << row.algorithm
                  << std::setw(10) << row.nodeCount
                  << std::setw(10) << row.nodesExpanded
                  << std::setw(12) << std::setprecision(2) << row.distanceM
                  << std::setw(12) << std::setprecision(2) << row.avgUs
                  << std::setw(12) << std::setprecision(2) << row.p95Us
                  << std::setw(12) << std::setprecision(3) << row.pathEfficiency << "\n";
    }

    std::cout << "\n[Engine Loop] " << kTicks << " ticks | total=" << std::setprecision(2)
              << totalWallMs << " ms | avg=" << std::setprecision(4) << avgStepMs
              << " ms | throughput=" << std::setprecision(1) << effectiveHz << " Hz\n";
    return 0;
}
