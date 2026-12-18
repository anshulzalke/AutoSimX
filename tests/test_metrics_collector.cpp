#include "autosimx/analytics/MetricsCollector.hpp"
#include "autosimx/core/SimulationEngine.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

using autosimx::analytics::EventSeverity;
using autosimx::analytics::MetricsCollector;
using autosimx::core::SimulationEngine;
using autosimx::vehicle::VehicleState;

TEST(MetricsCollectorTest, IntegratesStraightLineTravelDistanceAndSpeeds) {
    MetricsCollector collector;
    collector.setInitialPosition(0.0, 0.0);

    // 10 steps at 5.0 m/s over dt = 0.02 -> 0.1 m per step = 1.0 m total
    // followed by 10 steps at 15.0 m/s over dt = 0.02 -> 0.3 m per step = 3.0 m total
    double x = 0.0;
    double t = 0.0;
    for (int i = 0; i < 10; ++i) {
        t += 0.02;
        x += 0.1;
        collector.recordStep(t, VehicleState{.x = x, .y = 0.0, .speed = 5.0}, 0.02, 0.1, 0.05, false, 0, 0);
    }
    for (int i = 0; i < 10; ++i) {
        t += 0.02;
        x += 0.3;
        collector.recordStep(t, VehicleState{.x = x, .y = 0.0, .speed = 15.0}, 0.02, 0.3, 0.15, true, 1, 2);
    }

    const auto& s = collector.summary();
    EXPECT_EQ(s.sampleCount, 20U);
    EXPECT_NEAR(s.totalTime, 0.40, 1e-9);
    EXPECT_NEAR(s.totalDistance, 4.0, 1e-9);
    EXPECT_NEAR(s.currentSpeed, 15.0, 1e-9);
    EXPECT_NEAR(s.averageSpeed, 10.0, 1e-9);
    EXPECT_NEAR(s.maxSpeed, 15.0, 1e-9);
    EXPECT_NEAR(s.averageTrackingError, 0.2, 1e-9);
    EXPECT_NEAR(s.maxTrackingError, 0.3, 1e-9);
    EXPECT_TRUE(s.destinationReached);
    EXPECT_EQ(s.collisionCount, 1U);
    EXPECT_EQ(s.emergencyBrakeCount, 2U);
}

TEST(MetricsCollectorTest, ExportsValidCsvAndRejectsInvalidPath) {
    MetricsCollector collector;
    collector.recordRoutePlan(1.25, true, 3, 120.0);
    collector.recordStep(0.02, VehicleState{.x = 0.2, .y = 0.0, .speed = 10.0}, 0.02, 0.05, 0.12, false, 0, 0);
    collector.recordStep(0.04, VehicleState{.x = 0.4, .y = 0.0, .speed = 10.0}, 0.02, 0.04, 0.10, true, 0, 1);

    // Fail gracefully on invalid path
    const auto badExport = collector.exportCsv("/nonexistent_autosimx_dir/sub/report.csv");
    EXPECT_FALSE(badExport.ok);
    EXPECT_FALSE(badExport.errorMessage.empty());

    // Valid export into temp file
    const auto tempPath = std::filesystem::temp_directory_path() / "autosimx_test_report.csv";
    std::error_code ec;
    std::filesystem::remove(tempPath, ec);

    const auto goodExport = collector.exportCsv(tempPath.string());
    ASSERT_TRUE(goodExport.ok) << goodExport.errorMessage;

    std::ifstream in(tempPath);
    ASSERT_TRUE(in.is_open());
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string csv = ss.str();

    EXPECT_NE(csv.find("# AutoSimX Analytics Export"), std::string::npos);
    EXPECT_NE(csv.find("# total_distance_m,0.4000"), std::string::npos);
    EXPECT_NE(csv.find("# destination_reached,true"), std::string::npos);
    EXPECT_NE(csv.find("# emergency_brake_count,1"), std::string::npos);
    EXPECT_NE(csv.find("time_s,x_m,y_m,speed_mps,tracking_error_m,step_time_ms"), std::string::npos);
    EXPECT_NE(csv.find("0.0200,0.2000,0.0000,10.0000,0.0500"), std::string::npos);

    std::filesystem::remove(tempPath, ec);
}

TEST(MetricsCollectorTest, SimulationEngineTracksMetricsAndResetsCleanly) {
    SimulationEngine engine;
    const auto route = engine.planRoute(0, 1, true);
    ASSERT_TRUE(route.found);

    for (int i = 0; i < 400; ++i) {
        engine.step();
    }

    const auto& summary = engine.metrics().summary();
    EXPECT_EQ(summary.sampleCount, 400U);
    EXPECT_GT(summary.totalDistance, 30.0);
    EXPECT_GT(summary.maxSpeed, 5.0);
    EXPECT_GE(summary.routePlanningTimeMs, 0.0);
    EXPECT_FALSE(engine.metrics().eventLog().empty());

    engine.reset();
    EXPECT_EQ(engine.metrics().summary().sampleCount, 0U);
    EXPECT_DOUBLE_EQ(engine.metrics().summary().totalDistance, 0.0);
    EXPECT_TRUE(engine.metrics().history().empty());
    EXPECT_TRUE(engine.metrics().eventLog().empty());
}

} // namespace
