#include "autosimx/analytics/MetricsCollector.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <utility>

namespace autosimx::analytics {

MetricsCollector::MetricsCollector(std::size_t maxHistorySamples,
                                   std::size_t maxLogEntries)
    : maxHistorySamples_(std::max<std::size_t>(1, maxHistorySamples)),
      maxLogEntries_(std::max<std::size_t>(1, maxLogEntries)) {}

void MetricsCollector::reset() noexcept {
    summary_ = {};
    history_.clear();
    vehicleRecords_.clear();
    eventLog_.clear();
    prevX_ = 0.0;
    prevY_ = 0.0;
    speedSum_ = 0.0;
    trackingErrorSum_ = 0.0;
    stepTimeSumMs_ = 0.0;
    nextSequenceId_ = 1;
}

void MetricsCollector::clearEventLog() noexcept {
    eventLog_.clear();
}

void MetricsCollector::setInitialPosition(double x, double y) noexcept {
    prevX_ = x;
    prevY_ = y;
}

void MetricsCollector::recordRoutePlan(double planningTimeMs,
                                       bool found,
                                       std::size_t waypointCount,
                                       double totalRouteDistance) {
    summary_.routePlanningTimeMs = std::max(0.0, planningTimeMs);
    if (found) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2)
            << "A* route planned (" << waypointCount << " waypoints, "
            << totalRouteDistance << " m) in " << summary_.routePlanningTimeMs << " ms.";
        logEvent(summary_.totalTime, EventSeverity::Info, "AStarPlanner", oss.str());
    } else {
        logEvent(summary_.totalTime, EventSeverity::Warning, "AStarPlanner",
                 "Route planning failed: unreachable or invalid destination.");
    }
}

void MetricsCollector::recordStep(double simTime,
                                  const vehicle::VehicleState& state,
                                  double dt,
                                  double trackingError,
                                  double stepExecutionMs,
                                  bool destinationReached,
                                  std::uint64_t collisionCount,
                                  std::uint64_t emergencyBrakeCount) {
    (void)dt;
    const double stepDist = std::hypot(state.x - prevX_, state.y - prevY_);
    prevX_ = state.x;
    prevY_ = state.y;

    const double absSpeed = std::abs(state.speed);
    const double clampedError = std::max(0.0, trackingError);
    const double clampedStepMs = std::max(0.0, stepExecutionMs);

    ++summary_.sampleCount;
    summary_.totalTime = std::max(0.0, simTime);
    summary_.totalDistance += stepDist;
    summary_.currentSpeed = absSpeed;
    speedSum_ += absSpeed;
    summary_.averageSpeed = speedSum_ / static_cast<double>(summary_.sampleCount);
    summary_.maxSpeed = std::max(summary_.maxSpeed, absSpeed);

    summary_.destinationReached = destinationReached;
    summary_.collisionCount = collisionCount;
    summary_.emergencyBrakeCount = emergencyBrakeCount;

    summary_.currentTrackingError = clampedError;
    trackingErrorSum_ += clampedError;
    summary_.averageTrackingError = trackingErrorSum_ / static_cast<double>(summary_.sampleCount);
    summary_.maxTrackingError = std::max(summary_.maxTrackingError, clampedError);

    summary_.lastStepTimeMs = clampedStepMs;
    stepTimeSumMs_ += clampedStepMs;
    summary_.averageStepTimeMs = stepTimeSumMs_ / static_cast<double>(summary_.sampleCount);
    summary_.effectiveUpdateHz = summary_.averageStepTimeMs > 1e-6
        ? (1000.0 / summary_.averageStepTimeMs)
        : 0.0;

    if (history_.size() >= maxHistorySamples_) {
        history_.pop_front();
    }
    history_.push_back(TelemetrySample{
        .time = summary_.totalTime,
        .x = state.x,
        .y = state.y,
        .speed = absSpeed,
        .trackingError = clampedError,
        .stepTimeMs = clampedStepMs
    });
}

void MetricsCollector::logEvent(double simTime,
                                EventSeverity severity,
                                std::string source,
                                std::string message) {
    if (eventLog_.size() >= maxLogEntries_) {
        eventLog_.pop_front();
    }
    eventLog_.push_back(EventLogEntry{
        .sequenceId = nextSequenceId_++,
        .timestamp = simTime,
        .severity = severity,
        .source = std::move(source),
        .message = std::move(message)
    });
}

void MetricsCollector::recordVehicleTelemetry(VehicleTelemetryRecord record) {
    if (vehicleRecords_.size() >= maxVehicleRecords_) {
        vehicleRecords_.pop_front();
    }
    vehicleRecords_.push_back(std::move(record));
}

CsvExportResult MetricsCollector::exportCsv(const std::string& filePath) const {
    CsvExportResult result{};
    if (filePath.empty()) {
        result.errorMessage = "Export path is empty.";
        return result;
    }

    std::ofstream out(filePath);
    if (!out.is_open()) {
        result.errorMessage = "Failed to open CSV output file: " + filePath;
        return result;
    }

    out << std::fixed << std::setprecision(4);
    out << "# AutoSimX Analytics Export\n";
    out << "# total_time_s," << summary_.totalTime << "\n";
    out << "# total_distance_m," << summary_.totalDistance << "\n";
    out << "# average_speed_mps," << summary_.averageSpeed << "\n";
    out << "# max_speed_mps," << summary_.maxSpeed << "\n";
    out << "# route_planning_time_ms," << summary_.routePlanningTimeMs << "\n";
    out << "# destination_reached," << (summary_.destinationReached ? "true" : "false") << "\n";
    out << "# collision_count," << summary_.collisionCount << "\n";
    out << "# emergency_brake_count," << summary_.emergencyBrakeCount << "\n";
    out << "# average_tracking_error_m," << summary_.averageTrackingError << "\n";
    out << "# max_tracking_error_m," << summary_.maxTrackingError << "\n";
    out << "# average_step_time_ms," << summary_.averageStepTimeMs << "\n";
    out << "\n";
    out << "time_s,x_m,y_m,speed_mps,tracking_error_m,step_time_ms\n";

    for (const auto& sample : history_) {
        out << sample.time << ","
            << sample.x << ","
            << sample.y << ","
            << sample.speed << ","
            << sample.trackingError << ","
            << sample.stepTimeMs << "\n";
    }

    out.flush();
    if (!out.good()) {
        result.errorMessage = "I/O error while writing CSV file: " + filePath;
        return result;
    }

    result.ok = true;
    return result;
}

CsvExportResult MetricsCollector::exportVehicleLogCsv(const std::string& filePath) const {
    CsvExportResult result{};
    if (filePath.empty()) {
        result.errorMessage = "Vehicle log export path is empty.";
        return result;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path targetPath(filePath);
    if (targetPath.has_parent_path()) {
        fs::create_directories(targetPath.parent_path(), ec);
    }

    std::ofstream out(filePath);
    if (!out.is_open()) {
        result.errorMessage = "Failed to open vehicle log CSV file: " + filePath;
        return result;
    }

    out << std::fixed << std::setprecision(4);
    out << "sim_time_s,vehicle_id,role,x_m,y_m,heading_rad,speed_mps,accel_mps2,"
           "planner_status,v2v_signal,yield_to_id,active_links_count,nearest_obstacle_dist_m,collision_flag,aeb_active\n";

    for (const auto& r : vehicleRecords_) {
        out << r.simTimeSeconds << ","
            << r.vehicleId << ","
            << r.role << ","
            << r.x << ","
            << r.y << ","
            << r.headingRad << ","
            << r.speedMps << ","
            << r.accelMps2 << ","
            << r.plannerStatus << ","
            << r.v2vSignal << ","
            << (r.yieldToId.empty() ? "none" : r.yieldToId) << ","
            << r.activeLinksCount << ","
            << r.nearestObstacleDistM << ","
            << (r.collisionFlag ? 1 : 0) << ","
            << (r.aebActive ? 1 : 0) << "\n";
    }

    out.flush();
    if (!out.good()) {
        result.errorMessage = "I/O error while writing vehicle log CSV: " + filePath;
        return result;
    }

    result.ok = true;
    return result;
}

const SummaryMetrics& MetricsCollector::summary() const noexcept {
    return summary_;
}

const std::deque<TelemetrySample>& MetricsCollector::history() const noexcept {
    return history_;
}

const std::deque<VehicleTelemetryRecord>& MetricsCollector::vehicleRecords() const noexcept {
    return vehicleRecords_;
}

std::size_t MetricsCollector::recordedVehicleRowCount() const noexcept {
    return vehicleRecords_.size();
}

const std::deque<EventLogEntry>& MetricsCollector::eventLog() const noexcept {
    return eventLog_;
}

} // namespace autosimx::analytics
