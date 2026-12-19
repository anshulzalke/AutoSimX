#include "autosimx/core/MultithreadedRunner.hpp"
#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/planning/AStarPlanner.hpp"
#include "autosimx/planning/DijkstraPlanner.hpp"
#include "autosimx/world/Environment.hpp"
#include "autosimx/world/GeoCoordinate.hpp"
#include "autosimx/world/RoadGraph.hpp"
#include "autosimx/world/StaticObstacle.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <thread>

namespace {

using autosimx::core::Mode;
using autosimx::core::MultithreadedRunner;
using autosimx::core::SimulationEngine;
using autosimx::planning::AStarPlanner;
using autosimx::planning::DijkstraPlanner;
using autosimx::world::EnvironmentConditions;
using autosimx::world::GeoCoordinateMapper;
using autosimx::world::ObstacleType;
using autosimx::world::RoadGraph;
using autosimx::world::StaticObstacle;
using autosimx::world::TerrainType;
using autosimx::world::WeatherType;

RoadGraph makeTestGrid(std::size_t rows, std::size_t cols) {
    RoadGraph g;
    for (std::size_t r = 0; r < rows; ++r) {
        for (std::size_t c = 0; c < cols; ++c) {
            g.addNode("N_" + std::to_string(r) + "_" + std::to_string(c),
                      static_cast<double>(c) * 20.0,
                      static_cast<double>(r) * 20.0);
        }
    }
    for (std::size_t r = 0; r < rows; ++r) {
        for (std::size_t c = 0; c < cols; ++c) {
            const auto id = r * cols + c;
            if (c + 1 < cols) g.addBidirectionalEdge(id, id + 1, 12.0);
            if (r + 1 < rows) g.addBidirectionalEdge(id, id + cols, 12.0);
        }
    }
    return g;
}

TEST(DijkstraAndAStarTest, OptimalPathMatchesAndAStarExpandsNoMoreNodes) {
    const RoadGraph grid = makeTestGrid(8, 8);
    const AStarPlanner astar;
    const DijkstraPlanner dijkstra;

    const auto aRes = astar.plan(grid, 0, grid.nodeCount() - 1);
    const auto dRes = dijkstra.plan(grid, 0, grid.nodeCount() - 1);

    ASSERT_TRUE(aRes.found);
    ASSERT_TRUE(dRes.found);
    EXPECT_NEAR(aRes.totalDistance, dRes.totalDistance, 1e-6);
    EXPECT_GT(aRes.nodesExpanded, 0u);
    EXPECT_GT(dRes.nodesExpanded, 0u);
    EXPECT_LE(aRes.nodesExpanded, dRes.nodesExpanded);
    EXPECT_GE(aRes.planningTimeUs, 0.0);
    EXPECT_GE(dRes.planningTimeUs, 0.0);
}

TEST(DijkstraAndAStarTest, HandlesInvalidAndTrivialQueries) {
    const RoadGraph grid = makeTestGrid(3, 3);
    const DijkstraPlanner dijkstra;

    const auto same = dijkstra.plan(grid, 2, 2);
    EXPECT_TRUE(same.found);
    EXPECT_DOUBLE_EQ(same.totalDistance, 0.0);
    EXPECT_EQ(same.nodesExpanded, 1u);

    const auto invalid = dijkstra.plan(grid, 0, 999);
    EXPECT_FALSE(invalid.found);
}

TEST(EnvironmentAndTelemetryTest, TerrainModifiersAffectFuelAndSpeedCap) {
    const auto normal = EnvironmentConditions::from(TerrainType::NormalRoad, WeatherType::Clear);
    const auto rough = EnvironmentConditions::from(TerrainType::RoughTerrain, WeatherType::Clear);
    const auto ag = EnvironmentConditions::from(TerrainType::AgriculturalField, WeatherType::Clear);
    const auto lowVis = EnvironmentConditions::from(TerrainType::LowVisibility, WeatherType::Fog);

    EXPECT_GT(rough.fuelRateMultiplier, normal.fuelRateMultiplier);
    EXPECT_GT(ag.fuelRateMultiplier, rough.fuelRateMultiplier);
    EXPECT_LT(lowVis.visibilityMeters, normal.visibilityMeters);
    EXPECT_LT(rough.frictionMultiplier, normal.frictionMultiplier);

    SimulationEngine engineNormal;
    engineNormal.setMode(Mode::Manual);
    engineNormal.setControlCommand({.throttle = 0.8, .brake = 0.0, .targetSteeringAngle = 0.0});
    engineNormal.setTerrain(TerrainType::NormalRoad);

    SimulationEngine engineAg;
    engineAg.setMode(Mode::Manual);
    engineAg.setControlCommand({.throttle = 0.8, .brake = 0.0, .targetSteeringAngle = 0.0});
    engineAg.setTerrain(TerrainType::AgriculturalField);

    for (int i = 0; i < 100; ++i) {
        engineNormal.step();
        engineAg.step();
    }

    EXPECT_LT(engineNormal.vehicleState().fuelPercent, 100.0);
    EXPECT_LT(engineAg.vehicleState().fuelPercent, engineNormal.vehicleState().fuelPercent);
    EXPECT_LT(engineAg.vehicleState().batteryPercent, 100.0);
    EXPECT_GT(engineAg.vehicleState().distanceTraveledM, 0.0);
    EXPECT_GT(engineAg.vehicleState().engineTempC, 70.0);
}

TEST(GeoCoordinateTest, LocalToGpsRoundTripAndAgSwathGeneration) {
    const GeoCoordinateMapper mapper(41.5067, -90.5151, 180.0);
    const autosimx::world::Vec2 orig{45.0, -32.5};
    const auto gps = mapper.localToGps(orig);
    const auto back = mapper.gpsToLocal(gps);

    EXPECT_NEAR(back.x, orig.x, 1e-4);
    EXPECT_NEAR(back.y, orig.y, 1e-4);

    const auto swaths = GeoCoordinateMapper::generateAgFieldWaypoints(0.0, 0.0, 60.0, 24.0, 6.0);
    ASSERT_GE(swaths.size(), 8u);
    EXPECT_DOUBLE_EQ(swaths.front().x, 0.0);
    EXPECT_DOUBLE_EQ(swaths[1].x, 60.0);
    // Boustrophedon alternating direction
    EXPECT_DOUBLE_EQ(swaths[2].x, 60.0);
    EXPECT_DOUBLE_EQ(swaths[3].x, 0.0);
}

TEST(TypedObstaclesTest, EmergencyBrakingAndDynamicRecalculation) {
    SimulationEngine engine;
    const auto route = engine.planRoute(0, 2, true);
    ASSERT_TRUE(route.found);

    // Place a typed roadblock directly ahead of the ego vehicle
    const auto& s = engine.vehicleState();
    StaticObstacle roadblock{};
    roadblock.position = {s.x + 6.0, s.y};
    roadblock.length = 2.0;
    roadblock.width = 3.0;
    roadblock.label = "Test-Roadblock";
    roadblock.type = ObstacleType::Roadblock;
    const auto id = engine.addStaticObstacle(roadblock);
    EXPECT_GT(id, 0u);
    EXPECT_EQ(engine.roadGraph().staticObstacles().back().type, ObstacleType::Roadblock);

    engine.setMode(Mode::Manual);
    engine.setControlCommand({.throttle = 1.0, .brake = 0.0, .targetSteeringAngle = 0.0});
    for (int i = 0; i < 60; ++i) {
        engine.step();
    }
    EXPECT_TRUE(engine.emergencyBrakeCount() > 0 || engine.collisionCount() > 0);

    const auto recalc = engine.recalculateRoute(2);
    EXPECT_TRUE(recalc.found);
    EXPECT_GE(engine.recalculationCount(), 1u);
}

TEST(MultithreadedRunnerTest, RunsFiveWorkersSafelyWithLiveMutations) {
    MultithreadedRunner runner(20.0);
    runner.start();
    ASSERT_TRUE(runner.isRunning());

    std::this_thread::sleep_for(std::chrono::milliseconds(150));

    StaticObstacle rock{};
    rock.position = {10.0, 10.0};
    rock.type = ObstacleType::Rock;
    rock.label = "Live-Rock";
    EXPECT_GT(runner.addObstacleLive(rock), 0u);
    runner.setTerrainLive(TerrainType::AgriculturalField);
    runner.setWeatherLive(WeatherType::Rain);
    runner.addTrafficVehicleLive(5.0, 0.0, 0.0, 4.0, "Live-Tractor");

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    const auto snap = runner.latestSnapshot();
    EXPECT_TRUE(snap.contains("sim_time_s"));
    EXPECT_TRUE(snap.contains("environment"));
    EXPECT_TRUE(snap.contains("vehicle_telemetry"));
    EXPECT_TRUE(snap.contains("pipeline"));

    const auto m = runner.pipelineMetrics();
    EXPECT_GT(m.physicsTicks, 0u);
    EXPECT_GT(m.telemetrySnapshots, 0u);
    EXPECT_GT(m.obstacleChecks, 0u);
    EXPECT_GT(m.eventsProcessed, 0u);

    runner.stop();
    EXPECT_FALSE(runner.isRunning());
}

} // namespace
