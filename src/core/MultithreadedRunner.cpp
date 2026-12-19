#include "autosimx/core/MultithreadedRunner.hpp"
#include "autosimx/analytics/AIStateExporter.hpp"
#include "autosimx/planning/AStarPlanner.hpp"
#include "autosimx/planning/DijkstraPlanner.hpp"
#include "autosimx/safety/CollisionDetector.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"

#include <algorithm>
#include <chrono>
#include <limits>

namespace autosimx::core {

MultithreadedRunner::MultithreadedRunner(double telemetryHz)
    : telemetryHz_(std::clamp(telemetryHz, 1.0, 60.0)) {
    // Initialize default autonomous route so the world moves immediately on start()
    const auto& graph = engine_.roadGraph();
    if (graph.nodeCount() >= 2) {
        (void)engine_.planRoute(0, graph.nodeCount() - 1, true);
        engine_.setMode(Mode::Autonomous);
        engine_.setContinuousLoop(true);
    }
    latestSnapshot_ = analytics::AIStateExporter::buildJsonSnapshot(engine_);
}

MultithreadedRunner::~MultithreadedRunner() {
    stop();
}

void MultithreadedRunner::start() {
    bool expected = false;
    if (!running_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }

    paused_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(engineMutex_);
        engine_.resume();
    }

    enqueueEvent(0.0, "System", "Multithreaded simulation started (5 worker threads).");

    physicsThread_ = std::thread(&MultithreadedRunner::physicsLoop, this);
    navigationThread_ = std::thread(&MultithreadedRunner::navigationLoop, this);
    obstacleThread_ = std::thread(&MultithreadedRunner::obstacleLoop, this);
    telemetryThread_ = std::thread(&MultithreadedRunner::telemetryLoop, this);
    eventThread_ = std::thread(&MultithreadedRunner::eventLoop, this);
}

void MultithreadedRunner::stop() {
    bool expected = true;
    if (!running_.compare_exchange_strong(expected, false, std::memory_order_acq_rel)) {
        return;
    }

    wakeCv_.notify_all();
    eventCv_.notify_all();

    if (physicsThread_.joinable()) physicsThread_.join();
    if (navigationThread_.joinable()) navigationThread_.join();
    if (obstacleThread_.joinable()) obstacleThread_.join();
    if (telemetryThread_.joinable()) telemetryThread_.join();
    if (eventThread_.joinable()) eventThread_.join();
}

void MultithreadedRunner::reset() {
    epoch_.fetch_add(1, std::memory_order_acq_rel);
    double simTime = 0.0;
    {
        std::lock_guard<std::mutex> lock(engineMutex_);
        engine_.reset();
        if (!engine_.loadedScenario().has_value() && engine_.roadGraph().nodeCount() >= 2) {
            (void)engine_.planRoute(0, engine_.roadGraph().nodeCount() - 1, true);
            engine_.setMode(Mode::Autonomous);
            engine_.setContinuousLoop(true);
        }
        simTime = engine_.simulationTime();
        auto snap = analytics::AIStateExporter::buildJsonSnapshot(engine_);
        {
            std::lock_guard<std::mutex> mlock(metricsMutex_);
            metrics_.physicsTicks = 0;
            metrics_.navigationCycles = 0;
            metrics_.obstacleChecks = 0;
            metrics_.telemetrySnapshots = 0;
            metrics_.eventsProcessed = 0;
            snap["pipeline"] = {
                {"physics_ticks", 0},
                {"navigation_cycles", 0},
                {"obstacle_checks", 0},
                {"telemetry_snapshots", 0},
                {"events_processed", 0},
                {"last_astar_us", 0.0},
                {"last_dijkstra_us", 0.0},
                {"last_astar_expanded", 0},
                {"last_dijkstra_expanded", 0}
            };
        }
        std::lock_guard<std::mutex> slock(snapshotMutex_);
        latestSnapshot_ = std::move(snap);
    }
    enqueueEvent(simTime, "System", "Simulation state reset.");
}

bool MultithreadedRunner::loadScenarioFile(const std::string& path, std::string& outError) {
    std::lock_guard<std::mutex> lock(engineMutex_);
    const auto loaded = scenario::ScenarioLoader::loadFromFile(path, engine_.roadGraph());
    if (!loaded.ok) {
        outError = loaded.errorMessage;
        return false;
    }
    engine_.loadScenario(loaded.scenario);
    engine_.setMode(Mode::Autonomous);
    engine_.setContinuousLoop(true);
    auto snap = analytics::AIStateExporter::buildJsonSnapshot(engine_);
    {
        std::lock_guard<std::mutex> slock(snapshotMutex_);
        latestSnapshot_ = std::move(snap);
    }
    enqueueEvent(engine_.simulationTime(), "Scenario", "Loaded scenario: " + loaded.scenario.name);
    return true;
}

std::uint64_t MultithreadedRunner::addObstacleLive(const world::StaticObstacle& obstacle) {
    std::uint64_t id = 0;
    double simTime = 0.0;
    {
        std::lock_guard<std::mutex> lock(engineMutex_);
        id = engine_.addStaticObstacle(obstacle);
        simTime = engine_.simulationTime();
    }
    enqueueEvent(simTime, "Obstacle",
                 std::string("Added ") + world::obstacleTypeToString(obstacle.type) +
                 " obstacle #" + std::to_string(id));
    return id;
}

void MultithreadedRunner::addTrafficVehicleLive(double x, double y, double heading, double speed, const std::string& label) {
    double simTime = 0.0;
    {
        std::lock_guard<std::mutex> lock(engineMutex_);
        traffic::TrafficVehicleConfig cfg{};
        cfg.label = label.empty() ? "LiveVehicle" : label;
        cfg.desiredSpeed = std::max(1.0, speed);
        cfg.initialState = vehicle::VehicleState{x, y, heading, speed};
        cfg.loopRoute = true;
        cfg.waypoints = {
            world::Vec2{x, y},
            world::Vec2{x + std::cos(heading) * 40.0, y + std::sin(heading) * 40.0},
            world::Vec2{x, y}
        };
        engine_.addTrafficVehicle(std::move(cfg));
        simTime = engine_.simulationTime();
    }
    enqueueEvent(simTime, "Vehicle", "Spawned live traffic vehicle: " + label);
}

void MultithreadedRunner::setTerrainLive(world::TerrainType terrain) {
    double simTime = 0.0;
    {
        std::lock_guard<std::mutex> lock(engineMutex_);
        engine_.setTerrain(terrain);
        simTime = engine_.simulationTime();
    }
    enqueueEvent(simTime, "Environment",
                 std::string("Terrain switched to ") + world::EnvironmentConditions::terrainToString(terrain));
}

void MultithreadedRunner::setWeatherLive(world::WeatherType weather) {
    double simTime = 0.0;
    {
        std::lock_guard<std::mutex> lock(engineMutex_);
        engine_.setWeather(weather);
        simTime = engine_.simulationTime();
    }
    enqueueEvent(simTime, "Environment",
                 std::string("Weather switched to ") + world::EnvironmentConditions::weatherToString(weather));
}

void MultithreadedRunner::setPausedLive(bool paused) {
    paused_.store(paused, std::memory_order_release);
    std::lock_guard<std::mutex> lock(engineMutex_);
    if (paused) engine_.pause();
    else engine_.resume();
}

void MultithreadedRunner::setTelemetryCallback(TelemetryCallback cb) {
    std::lock_guard<std::mutex> lock(callbackMutex_);
    telemetryCallback_ = std::move(cb);
}

nlohmann::json MultithreadedRunner::latestSnapshot() const {
    std::lock_guard<std::mutex> lock(snapshotMutex_);
    return latestSnapshot_;
}

PipelineMetrics MultithreadedRunner::pipelineMetrics() const {
    std::lock_guard<std::mutex> lock(metricsMutex_);
    return metrics_;
}

std::deque<ProcessedEvent> MultithreadedRunner::recentEvents(std::size_t maxCount) const {
    std::lock_guard<std::mutex> lock(eventMutex_);
    if (processedEvents_.size() <= maxCount) {
        return processedEvents_;
    }
    return std::deque<ProcessedEvent>(
        processedEvents_.end() - static_cast<std::ptrdiff_t>(maxCount),
        processedEvents_.end());
}

void MultithreadedRunner::enqueueEvent(double simTimeS, std::string category, std::string message) {
    {
        std::lock_guard<std::mutex> lock(eventMutex_);
        if (pendingEvents_.size() >= 256) {
            pendingEvents_.pop_front();
        }
        pendingEvents_.push_back(ProcessedEvent{
            .sequence = nextEventSeq_++,
            .simTimeS = simTimeS,
            .category = std::move(category),
            .message = std::move(message)
        });
    }
    eventCv_.notify_one();
}

void MultithreadedRunner::physicsLoop() {
    constexpr auto kStepInterval = std::chrono::milliseconds(20); // 50 Hz
    auto nextWake = std::chrono::steady_clock::now() + kStepInterval;

    while (running_.load(std::memory_order_acquire)) {
        if (!paused_.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(engineMutex_);
            engine_.step();
            std::lock_guard<std::mutex> mlock(metricsMutex_);
            ++metrics_.physicsTicks;
        }
        std::unique_lock<std::mutex> wlock(wakeMutex_);
        wakeCv_.wait_until(wlock, nextWake, [this] { return !running_.load(std::memory_order_acquire); });
        nextWake = std::chrono::steady_clock::now() + kStepInterval;
    }
}

void MultithreadedRunner::navigationLoop() {
    const planning::AStarPlanner astar;
    const planning::DijkstraPlanner dijkstra;

    while (running_.load(std::memory_order_acquire)) {
        world::RoadGraph graphCopy;
        {
            std::lock_guard<std::mutex> lock(engineMutex_);
            graphCopy = engine_.roadGraph();
        }
        if (graphCopy.nodeCount() >= 2) {
            const auto aRes = astar.plan(graphCopy, 0, graphCopy.nodeCount() - 1);
            const auto dRes = dijkstra.plan(graphCopy, 0, graphCopy.nodeCount() - 1);
            std::lock_guard<std::mutex> mlock(metricsMutex_);
            ++metrics_.navigationCycles;
            metrics_.lastAStarUs = aRes.planningTimeUs;
            metrics_.lastDijkstraUs = dRes.planningTimeUs;
            metrics_.lastAStarExpanded = aRes.nodesExpanded;
            metrics_.lastDijkstraExpanded = dRes.nodesExpanded;
        }
        std::unique_lock<std::mutex> wlock(wakeMutex_);
        wakeCv_.wait_for(wlock, std::chrono::milliseconds(250),
                         [this] { return !running_.load(std::memory_order_acquire); });
    }
}

void MultithreadedRunner::obstacleLoop() {
    while (running_.load(std::memory_order_acquire)) {
        double minClearance = 100.0;
        bool aebActive = false;
        double simTime = 0.0;
        {
            std::lock_guard<std::mutex> lock(engineMutex_);
            simTime = engine_.simulationTime();
            const auto& ego = engine_.vehicleState();
            const auto egoBox = safety::OrientedBox::fromVehicleState(
                ego, engine_.config().vehicleLength, engine_.config().vehicleWidth);
            double best = std::numeric_limits<double>::infinity();
            for (const auto& obs : engine_.roadGraph().staticObstacles()) {
                best = std::min(best, safety::CollisionDetector::distanceBetween(
                    egoBox, safety::OrientedBox::fromObstacle(obs)));
            }
            for (const auto& tv : engine_.trafficVehicles()) {
                best = std::min(best, safety::CollisionDetector::distanceBetween(
                    egoBox, safety::OrientedBox::fromVehicleState(
                        tv.state(), tv.config().length, tv.config().width)));
            }
            if (std::isfinite(best)) {
                minClearance = best;
            }
            aebActive = (engine_.plannerStatus() == PlannerStatus::EmergencyBrake);
        }
        {
            std::lock_guard<std::mutex> mlock(metricsMutex_);
            ++metrics_.obstacleChecks;
            metrics_.minObstacleClearanceM = minClearance;
            metrics_.emergencyBrakeActive = aebActive;
        }
        if (aebActive) {
            enqueueEvent(simTime, "Safety", "AEB active: minimum clearance " + std::to_string(minClearance) + " m");
        }
        std::unique_lock<std::mutex> wlock(wakeMutex_);
        wakeCv_.wait_for(wlock, std::chrono::milliseconds(60),
                         [this] { return !running_.load(std::memory_order_acquire); });
    }
}

void MultithreadedRunner::telemetryLoop() {
    const auto interval = std::chrono::microseconds(
        static_cast<std::int64_t>(1'000'000.0 / telemetryHz_));

    while (running_.load(std::memory_order_acquire)) {
        nlohmann::json snap;
        {
            std::lock_guard<std::mutex> lock(engineMutex_);
            snap = analytics::AIStateExporter::buildJsonSnapshot(engine_);
        }
        {
            std::lock_guard<std::mutex> mlock(metricsMutex_);
            ++metrics_.telemetrySnapshots;
            snap["pipeline"] = {
                {"physics_ticks", metrics_.physicsTicks},
                {"navigation_cycles", metrics_.navigationCycles},
                {"obstacle_checks", metrics_.obstacleChecks},
                {"telemetry_snapshots", metrics_.telemetrySnapshots},
                {"events_processed", metrics_.eventsProcessed},
                {"last_astar_us", metrics_.lastAStarUs},
                {"last_dijkstra_us", metrics_.lastDijkstraUs},
                {"last_astar_expanded", metrics_.lastAStarExpanded},
                {"last_dijkstra_expanded", metrics_.lastDijkstraExpanded}
            };
        }
        {
            std::lock_guard<std::mutex> slock(snapshotMutex_);
            latestSnapshot_ = snap;
        }
        TelemetryCallback cb;
        {
            std::lock_guard<std::mutex> clock(callbackMutex_);
            cb = telemetryCallback_;
        }
        if (cb) {
            cb(snap);
        }
        std::unique_lock<std::mutex> wlock(wakeMutex_);
        wakeCv_.wait_for(wlock, interval,
                         [this] { return !running_.load(std::memory_order_acquire); });
    }
}

void MultithreadedRunner::eventLoop() {
    while (running_.load(std::memory_order_acquire)) {
        std::unique_lock<std::mutex> lock(eventMutex_);
        eventCv_.wait(lock, [this] {
            return !pendingEvents_.empty() || !running_.load(std::memory_order_acquire);
        });
        while (!pendingEvents_.empty()) {
            ProcessedEvent ev = std::move(pendingEvents_.front());
            pendingEvents_.pop_front();
            processedEvents_.push_back(std::move(ev));
            if (processedEvents_.size() > 200) {
                processedEvents_.pop_front();
            }
            std::lock_guard<std::mutex> mlock(metricsMutex_);
            ++metrics_.eventsProcessed;
        }
    }
}

} // namespace autosimx::core
