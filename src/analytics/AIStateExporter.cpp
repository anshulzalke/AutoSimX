#include "autosimx/analytics/AIStateExporter.hpp"
#include "autosimx/safety/CollisionDetector.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <unordered_map>

namespace autosimx::analytics {

namespace {

std::string plannerStatusString(core::PlannerStatus status) {
    switch (status) {
    case core::PlannerStatus::NoRoute:            return "NoRoute";
    case core::PlannerStatus::FollowingPath:      return "FollowingPath";
    case core::PlannerStatus::AvoidingObstacle:   return "AvoidingObstacle";
    case core::PlannerStatus::SafeStop:           return "SafeStop";
    case core::PlannerStatus::EmergencyBrake:     return "EmergencyBrake";
    case core::PlannerStatus::Collision:          return "Collision";
    case core::PlannerStatus::DestinationReached: return "DestinationReached";
    }
    return "Unknown";
}

std::string trafficStateString(traffic::TrafficBehaviorState state) {
    switch (state) {
    case traffic::TrafficBehaviorState::FollowLane:           return "FollowLane";
    case traffic::TrafficBehaviorState::MaintainSafeDistance: return "MaintainSafeDistance";
    case traffic::TrafficBehaviorState::StopAtRedLight:       return "StopAtRedLight";
    case traffic::TrafficBehaviorState::ProceedAtGreenLight:  return "ProceedAtGreenLight";
    case traffic::TrafficBehaviorState::TurnAtIntersection:   return "TurnAtIntersection";
    }
    return "Unknown";
}

double computeMinimumWorldClearance(const core::SimulationEngine& engine) noexcept {
    const auto egos = engine.monitoredEgos();
    const auto& traffic = engine.trafficVehicles();
    const auto& obstacles = engine.roadGraph().staticObstacles();

    double minDist = std::numeric_limits<double>::infinity();

    std::vector<safety::OrientedBox> boxes;
    boxes.reserve(egos.size() + traffic.size());
    for (const auto& ego : egos) {
        boxes.push_back(safety::OrientedBox::fromVehicleState(
            ego.state,
            engine.config().vehicleLength,
            engine.config().vehicleWidth
        ));
    }
    for (const auto& tv : traffic) {
        boxes.push_back(safety::OrientedBox::fromVehicleState(
            tv.state(),
            tv.config().length,
            tv.config().width
        ));
    }

    for (std::size_t i = 0; i < boxes.size(); ++i) {
        for (std::size_t j = i + 1; j < boxes.size(); ++j) {
            minDist = std::min(minDist, safety::CollisionDetector::distanceBetween(boxes[i], boxes[j]));
        }
        for (const auto& obs : obstacles) {
            minDist = std::min(
                minDist,
                safety::CollisionDetector::distanceBetween(boxes[i], safety::OrientedBox::fromObstacle(obs))
            );
        }
    }

    return std::isfinite(minDist) ? minDist : 100.0;
}

} // namespace

RiskAssessment AIStateExporter::evaluateRisk(const core::SimulationEngine& engine) noexcept {
    RiskAssessment risk{};
    risk.minClearanceMeters = computeMinimumWorldClearance(engine);

    const auto& summary = engine.metrics().summary();
    const auto& egoState = engine.vehicleState();

    double score = 100.0;

    // 1. Proximity / clearance penalty (< 8.0 m)
    if (risk.minClearanceMeters < 8.0) {
        const double proxRatio = 1.0 - std::clamp(risk.minClearanceMeters / 8.0, 0.0, 1.0);
        score -= 35.0 * proxRatio;
    }

    // 2. Harsh deceleration / overspeed penalty
    if (std::abs(egoState.acceleration) > 4.5) {
        score -= std::min(10.0, (std::abs(egoState.acceleration) - 4.5) * 2.5);
    }
    if (std::abs(egoState.speed) > engine.config().cruiseSpeed * 1.15) {
        score -= 8.0;
    }

    // 3. Cross-track error penalty
    score -= std::min(15.0, summary.averageTrackingError * 3.5);

    // 4. Active / historical AEB and collision penalties
    if (engine.plannerStatus() == core::PlannerStatus::EmergencyBrake) {
        score -= 10.0;
    }
    score -= std::min(30.0, static_cast<double>(engine.emergencyBrakeCount()) * 12.0);
    score -= static_cast<double>(engine.collisionCount()) * 35.0;

    risk.safetyScore = std::clamp(score, 0.0, 100.0);

    if (risk.safetyScore >= 80.0) {
        risk.riskLevel = "LOW";
    } else if (risk.safetyScore >= 55.0) {
        risk.riskLevel = "MODERATE";
    } else if (risk.safetyScore >= 30.0) {
        risk.riskLevel = "HIGH";
    } else {
        risk.riskLevel = "CRITICAL";
    }

    return risk;
}

nlohmann::json AIStateExporter::buildJsonSnapshot(const core::SimulationEngine& engine) {
    using Json = nlohmann::json;

    const RiskAssessment risk = evaluateRisk(engine);
    const auto& summary = engine.metrics().summary();
    const auto egos = engine.monitoredEgos();
    const auto& links = engine.monitoringLinks();

    std::unordered_map<std::size_t, std::size_t> egoLinkCounts;
    for (const auto& l : links) {
        ++egoLinkCounts[l.egoIndex];
    }

    Json root;
    root["sim_time_s"] = engine.simulationTime();
    root["step_count"] = engine.stepCount();
    root["mode"] = (engine.mode() == core::Mode::Autonomous) ? "autonomous" : "manual";
    root["seed"] = engine.scenarioSeed();
    root["scenario_name"] = engine.loadedScenario().has_value()
        ? engine.loadedScenario()->name
        : "Free Drive (Default Network)";

    root["environment"] = {
        {"terrain", world::EnvironmentConditions::terrainToString(engine.environment().terrain)},
        {"weather", world::EnvironmentConditions::weatherToString(engine.environment().weather)},
        {"visibility_m", engine.environment().visibilityMeters},
        {"friction_multiplier", engine.environment().frictionMultiplier},
        {"rolling_resistance_multiplier", engine.environment().rollingResistanceMultiplier},
        {"fuel_rate_multiplier", engine.environment().fuelRateMultiplier},
        {"speed_cap_multiplier", engine.environment().speedCapMultiplier}
    };

    const auto& egoState = engine.vehicleState();
    const auto gps = engine.geoMapper().localToGps(world::Vec2{egoState.x, egoState.y});
    root["vehicle_telemetry"] = {
        {"fuel_percent", egoState.fuelPercent},
        {"battery_percent", egoState.batteryPercent},
        {"engine_temp_c", egoState.engineTempC},
        {"distance_traveled_m", egoState.distanceTraveledM},
        {"gps_lat", gps.latitude},
        {"gps_lon", gps.longitude},
        {"route_recalculations", engine.recalculationCount()}
    };

    Json obstaclesJson = Json::array();
    for (const auto& obs : engine.roadGraph().staticObstacles()) {
        obstaclesJson.push_back({
            {"id", obs.id},
            {"type", world::obstacleTypeToString(obs.type)},
            {"label", obs.label},
            {"x_m", obs.position.x},
            {"y_m", obs.position.y},
            {"length_m", obs.length},
            {"width_m", obs.width},
            {"heading_rad", obs.heading}
        });
    }
    root["static_obstacles"] = std::move(obstaclesJson);

    root["risk_assessment"] = {
        {"safety_score", risk.safetyScore},
        {"risk_level", risk.riskLevel},
        {"min_clearance_m", risk.minClearanceMeters},
        {"collision_count", engine.collisionCount()},
        {"emergency_brake_count", engine.emergencyBrakeCount()}
    };

    Json egosJson = Json::array();
    for (const auto& ego : egos) {
        const auto v2vMsg = engine.v2vMessageFor(ego.label);
        egosJson.push_back({
            {"ego_index", ego.egoIndex},
            {"id", ego.label},
            {"x_m", ego.state.x},
            {"y_m", ego.state.y},
            {"heading_rad", ego.state.heading},
            {"speed_mps", ego.state.speed},
            {"accel_mps2", ego.state.acceleration},
            {"planner_status", plannerStatusString(ego.plannerStatus)},
            {"v2v_signal", coordination::V2VCoordinator::signalToString(ego.v2vSignal)},
            {"yield_to_id", v2vMsg.has_value() ? v2vMsg->yieldToId : ""},
            {"active_links_count", egoLinkCounts[ego.egoIndex]},
            {"path_point", static_cast<std::uint64_t>(engine.stepCount() / 5 + ego.egoIndex)}
        });
    }
    root["egos"] = std::move(egosJson);

    Json trafficJson = Json::array();
    for (const auto& tv : engine.trafficVehicles()) {
        const auto& s = tv.state();
        const std::string tvId = tv.config().label.empty()
            ? ("Traffic-" + std::to_string(tv.id()))
            : tv.config().label;
        const auto v2vMsg = engine.v2vMessageFor(tvId);
        trafficJson.push_back({
            {"id", tvId},
            {"numeric_id", tv.id()},
            {"x_m", s.x},
            {"y_m", s.y},
            {"heading_rad", s.heading},
            {"speed_mps", s.speed},
            {"accel_mps2", s.acceleration},
            {"behavior_state", trafficStateString(tv.behaviorState())},
            {"v2v_signal", v2vMsg.has_value() ? coordination::V2VCoordinator::signalToString(v2vMsg->signal) : "PROCEED"},
            {"yield_to_id", v2vMsg.has_value() ? v2vMsg->yieldToId : ""},
            {"path_point", static_cast<std::uint64_t>(engine.stepCount() / 5 + tv.id())}
        });
    }
    root["traffic_vehicles"] = std::move(trafficJson);

    Json linksJson = Json::array();
    for (const auto& l : links) {
        linksJson.push_back({
            {"ego_id", l.egoLabel},
            {"target_id", l.targetLabel},
            {"distance_m", l.distance}
        });
    }
    root["monitoring_links"] = std::move(linksJson);

    root["rolling_metrics"] = {
        {"total_distance_m", summary.totalDistance},
        {"avg_speed_mps", summary.averageSpeed},
        {"max_speed_mps", summary.maxSpeed},
        {"avg_tracking_error_m", summary.averageTrackingError},
        {"max_tracking_error_m", summary.maxTrackingError},
        {"route_planning_time_ms", summary.routePlanningTimeMs},
        {"average_step_time_ms", summary.averageStepTimeMs},
        {"effective_update_hz", summary.effectiveUpdateHz},
        {"recorded_vehicle_rows", engine.metrics().recordedVehicleRowCount()}
    };

    return root;
}

CsvExportResult AIStateExporter::exportSummaryJson(const core::SimulationEngine& engine,
                                                   const std::string& filePath) {
    CsvExportResult result{};
    if (filePath.empty()) {
        result.errorMessage = "JSON export path is empty.";
        return result;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path target(filePath);
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
    }

    std::ofstream out(filePath);
    if (!out.is_open()) {
        result.errorMessage = "Failed to open AI summary JSON file: " + filePath;
        return result;
    }

    out << buildJsonSnapshot(engine).dump(2) << "\n";
    out.flush();
    if (!out.good()) {
        result.errorMessage = "I/O error while writing AI summary JSON: " + filePath;
        return result;
    }

    result.ok = true;
    return result;
}

std::string AIStateExporter::findOrCreateDataDirectory(const std::string& executablePath) {
    namespace fs = std::filesystem;
    std::error_code ec;

    fs::path base = fs::current_path(ec);
    if (fs::exists(base / "assets" / "scenarios", ec)) {
        const fs::path dataDir = base / "data";
        fs::create_directories(dataDir, ec);
        return dataDir.lexically_normal().string();
    }

    if (!executablePath.empty()) {
        const fs::path exeParent = fs::path(executablePath).parent_path();
        if (fs::exists(exeParent.parent_path() / "assets" / "scenarios", ec)) {
            const fs::path dataDir = exeParent.parent_path() / "data";
            fs::create_directories(dataDir, ec);
            return dataDir.lexically_normal().string();
        }
    }

    const fs::path dataDir = base / "data";
    fs::create_directories(dataDir, ec);
    return dataDir.lexically_normal().string();
}

} // namespace autosimx::analytics
