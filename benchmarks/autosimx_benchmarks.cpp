#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/planning/AStarPlanner.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"
#include "autosimx/world/RoadGraph.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

namespace {

using autosimx::core::SimulationEngine;
using autosimx::planning::AStarPlanner;
using autosimx::scenario::ScenarioLoader;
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

double percentile(std::vector<double> sortedValues, double p) {
    if (sortedValues.empty()) {
        return 0.0;
    }
    std::sort(sortedValues.begin(), sortedValues.end());
    const std::size_t idx = static_cast<std::size_t>(
        std::clamp(p * static_cast<double>(sortedValues.size() - 1), 0.0, static_cast<double>(sortedValues.size() - 1))
    );
    return sortedValues[idx];
}

struct AStarBenchResult {
    std::size_t nodeCount{0};
    std::size_t iterations{0};
    std::size_t pathWaypoints{0};
    double pathLengthMeters{0.0};
    double avgMs{0.0};
    double p95Ms{0.0};
};

AStarBenchResult benchmarkAStar(std::size_t rows, std::size_t cols, std::size_t iterations) {
    const RoadGraph graph = buildGridGraph(rows, cols);
    const AStarPlanner planner;
    const NodeId start = 0;
    const NodeId goal = graph.nodeCount() - 1;

    // Warmup
    const auto warmup = planner.plan(graph, start, goal);

    std::vector<double> samplesMs;
    samplesMs.reserve(iterations);

    for (std::size_t i = 0; i < iterations; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        const auto res = planner.plan(graph, start, goal);
        const auto t1 = std::chrono::steady_clock::now();
        if (!res.found) {
            break;
        }
        samplesMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }

    const double sum = std::accumulate(samplesMs.begin(), samplesMs.end(), 0.0);
    return AStarBenchResult{
        .nodeCount = graph.nodeCount(),
        .iterations = samplesMs.size(),
        .pathWaypoints = warmup.waypoints.size(),
        .pathLengthMeters = warmup.totalDistance,
        .avgMs = samplesMs.empty() ? 0.0 : sum / static_cast<double>(samplesMs.size()),
        .p95Ms = percentile(samplesMs, 0.95)
    };
}

} // namespace

int main() {
    std::cout << "=== AutoSimX Performance Benchmarks ===\n\n";

    // 1. A* Route Planning Benchmark across 3 graph sizes
    const std::vector<AStarBenchResult> astarResults{
        benchmarkAStar(5, 5, 500),     // 25 nodes
        benchmarkAStar(10, 10, 300),   // 100 nodes
        benchmarkAStar(20, 20, 150)    // 400 nodes
    };

    std::cout << "[1] A* Global Route Planning (Corner-to-Corner)\n";
    std::cout << std::left
              << std::setw(12) << "Nodes"
              << std::setw(12) << "Runs"
              << std::setw(14) << "Waypoints"
              << std::setw(16) << "Path Len (m)"
              << std::setw(14) << "Avg (ms)"
              << std::setw(14) << "P95 (ms)" << "\n";
    std::cout << std::string(82, '-') << "\n";
    std::cout << std::fixed << std::setprecision(4);
    for (const auto& r : astarResults) {
        std::cout << std::left
                  << std::setw(12) << r.nodeCount
                  << std::setw(12) << r.iterations
                  << std::setw(14) << r.pathWaypoints
                  << std::setw(16) << std::setprecision(2) << r.pathLengthMeters
                  << std::setw(14) << std::setprecision(4) << r.avgMs
                  << std::setw(14) << r.p95Ms << "\n";
    }

    // 2. Fixed-timestep Simulation Loop Benchmark (5,000 ticks with traffic + obstacles)
    SimulationEngine engine;
    const std::string scenariosDir = ScenarioLoader::findScenariosDirectory();
    if (!scenariosDir.empty()) {
        const auto loaded = ScenarioLoader::loadFromFile(
            scenariosDir + "/07_multiple_vehicles.json",
            engine.roadGraph()
        );
        if (loaded.ok) {
            engine.loadScenario(loaded.scenario);
        }
    }

    constexpr std::size_t kTicks = 5000;
    std::vector<double> stepTimesMs;
    stepTimesMs.reserve(kTicks);

    const auto wallStart = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < kTicks; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        engine.step();
        const auto t1 = std::chrono::steady_clock::now();
        stepTimesMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
    const auto wallEnd = std::chrono::steady_clock::now();
    const double totalWallMs = std::chrono::duration<double, std::milli>(wallEnd - wallStart).count();
    const double avgStepMs = std::accumulate(stepTimesMs.begin(), stepTimesMs.end(), 0.0) /
                             static_cast<double>(stepTimesMs.size());
    const double p95StepMs = percentile(stepTimesMs, 0.95);
    const double effectiveHz = totalWallMs > 0.0
        ? (static_cast<double>(kTicks) / (totalWallMs / 1000.0))
        : 0.0;

    std::cout << "\n[2] SimulationEngine Fixed-Timestep Loop (" << kTicks << " ticks, "
              << engine.trafficVehicles().size() << " traffic vehicles, "
              << engine.roadGraph().staticObstacles().size() << " static obstacles)\n";
    std::cout << std::left
              << std::setw(14) << "Ticks"
              << std::setw(16) << "Total (ms)"
              << std::setw(14) << "Avg (ms)"
              << std::setw(14) << "P95 (ms)"
              << std::setw(16) << "Throughput (Hz)" << "\n";
    std::cout << std::string(74, '-') << "\n";
    std::cout << std::left
              << std::setw(14) << kTicks
              << std::setw(16) << std::setprecision(2) << totalWallMs
              << std::setw(14) << std::setprecision(4) << avgStepMs
              << std::setw(14) << p95StepMs
              << std::setw(16) << std::setprecision(1) << effectiveHz << "\n";

    return 0;
}
