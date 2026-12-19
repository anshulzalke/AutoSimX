#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace autosimx::backend {

struct SimulationRunRecord {
    std::uint64_t id{0};
    std::string scenarioName{};
    std::string terrain{"normal_road"};
    std::string weather{"clear"};
    double durationS{0.0};
    std::uint32_t activeVehicles{1};
    std::uint32_t collisions{0};
    bool success{true};
};

/**
 * @brief Repository storing simulation runs, collision incidents, and benchmark reports.
 *
 * Uses thread-safe in-memory storage by default on macOS (when libpqxx is absent),
 * while mirroring the exact PostgreSQL schema in backend/db/schema.sql.
 */
class SimulationRepository {
public:
    SimulationRepository() {
        // Seed initial state from zero fabricated metrics — starts empty until runs execute
    }

    std::uint64_t recordRun(SimulationRunRecord run) {
        std::lock_guard<std::mutex> lock(mutex_);
        run.id = nextRunId_++;
        runs_.push_back(std::move(run));
        return runs_.back().id;
    }

    void recordCollision(std::uint64_t runId, double simTimeS, const std::string& vehicleId,
                         double x, double y) {
        std::lock_guard<std::mutex> lock(mutex_);
        incidents_.push_back({
            {"run_id", runId},
            {"sim_time_s", simTimeS},
            {"vehicle_id", vehicleId},
            {"x_m", x},
            {"y_m", y}
        });
    }

    [[nodiscard]] nlohmann::json dashboardStats(std::uint32_t liveVehicles,
                                                std::uint64_t liveCollisions,
                                                double liveDurationS) const {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::size_t totalRuns = runs_.size() + 1;
        std::size_t successes = (liveCollisions == 0) ? 1 : 0;
        std::uint64_t totalCollisions = liveCollisions;
        double totalDuration = liveDurationS;

        for (const auto& r : runs_) {
            if (r.success) ++successes;
            totalCollisions += r.collisions;
            totalDuration += r.durationS;
        }

        const double successRate = totalRuns > 0
            ? (100.0 * static_cast<double>(successes) / static_cast<double>(totalRuns))
            : 100.0;
        const double avgDuration = totalRuns > 0
            ? (totalDuration / static_cast<double>(totalRuns))
            : 0.0;

        return nlohmann::json{
            {"total_simulations", totalRuns},
            {"active_vehicles", liveVehicles},
            {"success_rate_pct", successRate},
            {"collision_incidents", totalCollisions},
            {"avg_duration_s", avgDuration},
            {"storage_mode", storageMode_}
        };
    }

private:
    mutable std::mutex mutex_;
    std::vector<SimulationRunRecord> runs_{};
    std::vector<nlohmann::json> incidents_{};
    std::uint64_t nextRunId_{1};
    std::string storageMode_{"in_memory_postgres_compatible"};
};

} // namespace autosimx::backend
