#include "autosimx/analytics/AIStateExporter.hpp"
#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

using autosimx::analytics::AIStateExporter;
using autosimx::core::SimulationEngine;
using autosimx::scenario::ScenarioLoader;

std::string scenario08Path() {
    const std::string dir = ScenarioLoader::findScenariosDirectory();
    return (std::filesystem::path(dir) / "08_3d_intersection_monitor.json").string();
}

TEST(AIExporterTest, AllSevenVehiclesMoveSmoothlyInScenario08AndLogTelemetry) {
    SimulationEngine engine;
    const auto loaded = ScenarioLoader::loadFromFile(scenario08Path(), engine.roadGraph());
    ASSERT_TRUE(loaded.ok) << loaded.errorMessage;

    engine.loadScenario(loaded.scenario);

    // Run 2.0 s (100 steps at 50 Hz -> 20 samples at 10 Hz * 7 vehicles = 140 rows)
    for (int i = 0; i < 100; ++i) {
        engine.step();
    }

    EXPECT_EQ(engine.collisionCount(), 0U);
    EXPECT_EQ(engine.metrics().recordedVehicleRowCount(), 140U);

    // All 7 vehicles must be actively moving (none stuck at 0.00 m/s)
    const auto egos = engine.monitoredEgos();
    ASSERT_EQ(egos.size(), 2U);
    EXPECT_GT(egos[0].state.speed, 3.0);
    EXPECT_GT(egos[1].state.speed, 3.0);

    for (const auto& tv : engine.trafficVehicles()) {
        EXPECT_GT(tv.state().speed, 2.0) << "Stuck traffic vehicle: " << tv.config().label;
    }

    // Export 10 Hz vehicle log CSV and summary JSON
    const auto csvPath = std::filesystem::temp_directory_path() / "autosimx_ai_live_test.csv";
    const auto jsonPath = std::filesystem::temp_directory_path() / "autosimx_ai_summary_test.json";
    std::error_code ec;
    std::filesystem::remove(csvPath, ec);
    std::filesystem::remove(jsonPath, ec);

    const auto csvRes = engine.metrics().exportVehicleLogCsv(csvPath.string());
    ASSERT_TRUE(csvRes.ok) << csvRes.errorMessage;

    const auto jsonRes = AIStateExporter::exportSummaryJson(engine, jsonPath.string());
    ASSERT_TRUE(jsonRes.ok) << jsonRes.errorMessage;

    std::ifstream csvIn(csvPath);
    std::ostringstream csvBuf;
    csvBuf << csvIn.rdbuf();
    const std::string csvStr = csvBuf.str();
    EXPECT_NE(csvStr.find("sim_time_s,vehicle_id,role,x_m,y_m,heading_rad,speed_mps,accel_mps2,"
                          "planner_status,v2v_signal,yield_to_id,active_links_count,"
                          "nearest_obstacle_dist_m,collision_flag,aeb_active"),
              std::string::npos);
    EXPECT_NE(csvStr.find("Ego-Red,Ego,"), std::string::npos);
    EXPECT_NE(csvStr.find("Ego-Blue,Ego,"), std::string::npos);
    EXPECT_NE(csvStr.find("Traffic-1,Traffic,"), std::string::npos);

    const auto snapshot = AIStateExporter::buildJsonSnapshot(engine);
    EXPECT_EQ(snapshot.at("egos").size(), 2U);
    EXPECT_EQ(snapshot.at("traffic_vehicles").size(), 5U);
    EXPECT_GT(snapshot.at("risk_assessment").at("safety_score").get<double>(), 0.0);
    EXPECT_LE(snapshot.at("risk_assessment").at("safety_score").get<double>(), 100.0);

    std::filesystem::remove(csvPath, ec);
    std::filesystem::remove(jsonPath, ec);
}

TEST(AIExporterTest, RiskScoreReflectsCollisionsAndProximity) {
    SimulationEngine engine;
    const auto safeRisk = AIStateExporter::evaluateRisk(engine);
    EXPECT_DOUBLE_EQ(safeRisk.safetyScore, 100.0);
    EXPECT_EQ(safeRisk.riskLevel, "LOW");

    autosimx::core::SimulationConfig noAebCfg;
    noAebCfg.emergencyBrakingEnabled = false;
    SimulationEngine crashEngine(noAebCfg);
    crashEngine.addStaticObstacle(autosimx::world::StaticObstacle{
        .position = autosimx::world::Vec2{10.0, 0.0},
        .length = 2.0,
        .width = 4.0
    });
    crashEngine.setControlCommand(autosimx::vehicle::ControlCommand{.throttle = 1.0});
    for (int i = 0; i < 150; ++i) {
        crashEngine.step();
    }

    const auto crashRisk = AIStateExporter::evaluateRisk(crashEngine);
    EXPECT_LT(crashRisk.safetyScore, 60.0);
    EXPECT_NE(crashRisk.riskLevel, "LOW");
}

} // namespace
