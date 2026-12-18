#pragma once

#include "autosimx/vehicle/VehicleState.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>

namespace autosimx::analytics {

/**
 * @brief Severity level for simulation event log entries.
 */
enum class EventSeverity {
    Info,
    Warning,
    Critical
};

/**
 * @brief Timestamped structured event emitted by simulation subsystems.
 */
struct EventLogEntry {
    std::uint64_t sequenceId{0};
    double timestamp{0.0}; ///< Simulation time [s]
    EventSeverity severity{EventSeverity::Info};
    std::string source{};
    std::string message{};
};

/**
 * @brief Single time-series sample recorded after a fixed simulation step.
 */
struct TelemetrySample {
    double time{0.0};          ///< Simulation time [s]
    double x{0.0};             ///< Ego X position [m]
    double y{0.0};             ///< Ego Y position [m]
    double speed{0.0};         ///< Ego longitudinal speed magnitude [m/s]
    double trackingError{0.0}; ///< Cross-track distance to active route [m]
    double stepTimeMs{0.0};    ///< Measured engine step duration [ms]
};

/**
 * @brief Per-vehicle AI-ready telemetry record sampled at 10 Hz across all vehicles.
 */
struct VehicleTelemetryRecord {
    double simTimeSeconds{0.0};
    std::string vehicleId{};
    std::string role{};
    double x{0.0};
    double y{0.0};
    double headingRad{0.0};
    double speedMps{0.0};
    double accelMps2{0.0};
    std::string plannerStatus{};
    std::string v2vSignal{"PROCEED"};
    std::string yieldToId{};
    std::size_t activeLinksCount{0};
    double nearestObstacleDistM{0.0};
    bool collisionFlag{false};
    bool aebActive{false};
};

/**
 * @brief Aggregated real-time and summary metrics over the current run.
 */
struct SummaryMetrics {
    double totalTime{0.0};             ///< Total simulation time [s]
    double totalDistance{0.0};         ///< Integrated travel distance [m]
    double currentSpeed{0.0};          ///< Current ego speed [m/s]
    double averageSpeed{0.0};          ///< Sampled mean ego speed [m/s]
    double maxSpeed{0.0};              ///< Peak ego speed [m/s]
    double routePlanningTimeMs{0.0};   ///< Latest A* planning duration [ms]
    bool destinationReached{false};
    std::uint64_t collisionCount{0};
    std::uint64_t emergencyBrakeCount{0};
    double currentTrackingError{0.0};  ///< Current path tracking error [m]
    double averageTrackingError{0.0};  ///< Mean path tracking error [m]
    double maxTrackingError{0.0};      ///< Peak path tracking error [m]
    double lastStepTimeMs{0.0};        ///< Most recent step runtime [ms]
    double averageStepTimeMs{0.0};     ///< Mean step runtime [ms]
    double effectiveUpdateHz{0.0};     ///< Effective engine throughput [Hz]
    std::uint64_t sampleCount{0};
};

/**
 * @brief Result returned by CSV export.
 */
struct CsvExportResult {
    bool ok{false};
    std::string errorMessage{};
};

/**
 * @brief Qt-free metrics, time-series, event log, and CSV exporter for AutoSimX.
 */
class MetricsCollector {
public:
    explicit MetricsCollector(std::size_t maxHistorySamples = 3000,
                              std::size_t maxLogEntries = 500);

    /**
     * @brief Resets all accumulated metrics, samples, and event log entries.
     */
    void reset() noexcept;

    /**
     * @brief Clears only the event log entries while preserving numeric metrics.
     */
    void clearEventLog() noexcept;

    /**
     * @brief Anchors the initial ego pose so starting-pose placement is not counted as travel.
     */
    void setInitialPosition(double x, double y) noexcept;

    /**
     * @brief Records measured A* route planning duration and outcome.
     */
    void recordRoutePlan(double planningTimeMs,
                         bool found,
                         std::size_t waypointCount,
                         double totalRouteDistance);

    /**
     * @brief Records one fixed-timestep state update and measured execution time.
     */
    void recordStep(double simTime,
                    const vehicle::VehicleState& state,
                    double dt,
                    double trackingError,
                    double stepExecutionMs,
                    bool destinationReached,
                    std::uint64_t collisionCount,
                    std::uint64_t emergencyBrakeCount);

    /**
     * @brief Appends a structured event entry to the bounded log.
     */
    void logEvent(double simTime,
                  EventSeverity severity,
                  std::string source,
                  std::string message);

    /**
     * @brief Records one AI-ready per-vehicle telemetry row.
     */
    void recordVehicleTelemetry(VehicleTelemetryRecord record);

    /**
     * @brief Exports summary metrics and time-series history to a CSV file.
     */
    [[nodiscard]] CsvExportResult exportCsv(const std::string& filePath) const;

    /**
     * @brief Exports per-vehicle multi-agent telemetry rows to a CSV file.
     */
    [[nodiscard]] CsvExportResult exportVehicleLogCsv(const std::string& filePath) const;

    [[nodiscard]] const SummaryMetrics& summary() const noexcept;
    [[nodiscard]] const std::deque<TelemetrySample>& history() const noexcept;
    [[nodiscard]] const std::deque<VehicleTelemetryRecord>& vehicleRecords() const noexcept;
    [[nodiscard]] std::size_t recordedVehicleRowCount() const noexcept;
    [[nodiscard]] const std::deque<EventLogEntry>& eventLog() const noexcept;

private:
    std::size_t maxHistorySamples_;
    std::size_t maxLogEntries_;
    std::size_t maxVehicleRecords_{30000};

    SummaryMetrics summary_{};
    std::deque<TelemetrySample> history_{};
    std::deque<VehicleTelemetryRecord> vehicleRecords_{};
    std::deque<EventLogEntry> eventLog_{};

    double prevX_{0.0};
    double prevY_{0.0};
    double speedSum_{0.0};
    double trackingErrorSum_{0.0};
    double stepTimeSumMs_{0.0};
    std::uint64_t nextSequenceId_{1};
};

} // namespace autosimx::analytics
