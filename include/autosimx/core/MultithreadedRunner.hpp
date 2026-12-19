#pragma once

#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/world/Environment.hpp"
#include "autosimx/world/StaticObstacle.hpp"

#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace autosimx::core {

/**
 * @brief Lightweight processed event emitted by the Event Processing worker thread.
 */
struct ProcessedEvent {
    std::uint64_t sequence{0};
    double simTimeS{0.0};
    std::string category{};
    std::string message{};
};

/**
 * @brief Thread-safe snapshot published across Physics, Navigation, Obstacle,
 *        Telemetry, and Event Processing worker threads.
 */
struct PipelineMetrics {
    std::uint64_t physicsTicks{0};
    std::uint64_t navigationCycles{0};
    std::uint64_t obstacleChecks{0};
    std::uint64_t telemetrySnapshots{0};
    std::uint64_t eventsProcessed{0};
    bool emergencyBrakeActive{false};
    double minObstacleClearanceM{100.0};
    double lastAStarUs{0.0};
    double lastDijkstraUs{0.0};
    std::size_t lastAStarExpanded{0};
    std::size_t lastDijkstraExpanded{0};
};

/**
 * @brief Race-free C++20 multithreaded coordinator wrapping SimulationEngine.
 *
 * Dedicated threads separate:
 *   1. Physics / SimulationEngine stepping (fixed timestep)
 *   2. Navigation (periodic route-planning comparisons A* vs Dijkstra)
 *   3. Obstacle Processing (proximity & emergency braking evaluation)
 *   4. Telemetry (JSON snapshot generation at configurable Hz)
 *   5. Event Processing (async event queue consumer)
 */
class MultithreadedRunner {
public:
    using TelemetryCallback = std::function<void(const nlohmann::json&)>;

    explicit MultithreadedRunner(double telemetryHz = 15.0);
    ~MultithreadedRunner();

    MultithreadedRunner(const MultithreadedRunner&) = delete;
    MultithreadedRunner& operator=(const MultithreadedRunner&) = delete;

    /**
     * @brief Starts all worker threads. Safe to call multiple times (idempotent).
     */
    void start();

    /**
     * @brief Signals all worker threads to stop and joins them cleanly.
     */
    void stop();

    /**
     * @brief Resets the simulation engine state under lock.
     */
    void reset();

    /**
     * @brief Loads a scenario file or falls back to default urban/ag network.
     */
    bool loadScenarioFile(const std::string& path, std::string& outError);

    /**
     * @brief Thread-safe live mutation APIs for REST/WebSocket control plane.
     */
    std::uint64_t addObstacleLive(const world::StaticObstacle& obstacle);
    void addTrafficVehicleLive(double x, double y, double heading, double speed, const std::string& label);
    void setTerrainLive(world::TerrainType terrain);
    void setWeatherLive(world::WeatherType weather);
    void setPausedLive(bool paused);
    void setTelemetryCallback(TelemetryCallback cb);

    /**
     * @brief Returns the latest JSON telemetry snapshot without blocking the physics thread.
     */
    [[nodiscard]] nlohmann::json latestSnapshot() const;

    /**
     * @brief Returns a copy of worker pipeline counters for verification and diagnostics.
     */
    [[nodiscard]] PipelineMetrics pipelineMetrics() const;

    /**
     * @brief Returns recent processed events (newest last).
     */
    [[nodiscard]] std::deque<ProcessedEvent> recentEvents(std::size_t maxCount = 30) const;

    [[nodiscard]] bool isRunning() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] bool isPaused() const noexcept { return paused_.load(std::memory_order_acquire); }

private:
    void physicsLoop();
    void navigationLoop();
    void obstacleLoop();
    void telemetryLoop();
    void eventLoop();
    void enqueueEvent(double simTimeS, std::string category, std::string message);

    double telemetryHz_{15.0};

    mutable std::mutex engineMutex_;
    SimulationEngine engine_{};

    mutable std::mutex snapshotMutex_;
    nlohmann::json latestSnapshot_{};

    mutable std::mutex metricsMutex_;
    PipelineMetrics metrics_{};

    mutable std::mutex eventMutex_;
    std::condition_variable eventCv_;
    std::deque<ProcessedEvent> pendingEvents_{};
    std::deque<ProcessedEvent> processedEvents_{};
    std::uint64_t nextEventSeq_{1};

    mutable std::mutex callbackMutex_;
    TelemetryCallback telemetryCallback_{};

    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};
    std::atomic<std::uint64_t> epoch_{0};

    std::condition_variable wakeCv_;
    std::mutex wakeMutex_;

    std::thread physicsThread_;
    std::thread navigationThread_;
    std::thread obstacleThread_;
    std::thread telemetryThread_;
    std::thread eventThread_;
};

} // namespace autosimx::core
