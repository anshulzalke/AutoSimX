#pragma once

#include "autosimx/analytics/MetricsCollector.hpp"
#include "autosimx/core/SimulationEngine.hpp"

#include <nlohmann/json.hpp>

#include <string>

namespace autosimx::analytics {

/**
 * @brief Real-time driving risk and safety score derived from live telemetry.
 */
struct RiskAssessment {
    double safetyScore{100.0};        ///< [0.0, 100.0], higher is safer
    std::string riskLevel{"LOW"};     ///< LOW, MODERATE, HIGH, CRITICAL
    double minClearanceMeters{100.0}; ///< Minimum inter-vehicle / obstacle clearance [m]
};

/**
 * @brief Qt-free JSON exporter providing structured AI-ready world snapshots
 *        and deterministic risk scoring using nlohmann/json.
 */
class AIStateExporter {
public:
    /**
     * @brief Computes a deterministic [0, 100] safety score from current engine state.
     */
    [[nodiscard]] static RiskAssessment evaluateRisk(const core::SimulationEngine& engine) noexcept;

    /**
     * @brief Builds a complete structured JSON snapshot of the world, vehicles, links, and metrics.
     */
    [[nodiscard]] static nlohmann::json buildJsonSnapshot(const core::SimulationEngine& engine);

    /**
     * @brief Writes the structured JSON snapshot to `filePath` (creating parent directories).
     */
    [[nodiscard]] static CsvExportResult exportSummaryJson(const core::SimulationEngine& engine,
                                                           const std::string& filePath);

    /**
     * @brief Resolves a writable `data/` output directory relative to CWD or executable path.
     */
    [[nodiscard]] static std::string findOrCreateDataDirectory(const std::string& executablePath = {});
};

} // namespace autosimx::analytics
