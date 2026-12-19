#include "autosimx/backend/BenchmarkService.hpp"
#include "autosimx/backend/HttpWsServer.hpp"
#include "autosimx/backend/SimulationRepository.hpp"
#include "autosimx/core/MultithreadedRunner.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"
#include "autosimx/world/Environment.hpp"
#include "autosimx/world/StaticObstacle.hpp"

#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

namespace {

std::atomic<bool> gStopRequested{false};

void signalHandler(int /*sig*/) {
    gStopRequested.store(true);
}

autosimx::backend::HttpResponse jsonResp(int status, const nlohmann::json& j) {
    return autosimx::backend::HttpResponse{
        .status = status,
        .contentType = "application/json",
        .body = j.dump()
    };
}

} // namespace

int main(int argc, char* argv[]) {
    int port = 8080;
    if (const char* envPort = std::getenv("AUTOSIMX_PORT")) {
        port = std::max(1, std::atoi(envPort));
    }
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--port") {
            port = std::max(1, std::atoi(argv[i + 1]));
        }
    }

    std::signal(SIGINT, signalHandler);
    std::signal(SIGTERM, signalHandler);
    std::signal(SIGPIPE, SIG_IGN);

    autosimx::core::MultithreadedRunner runner(15.0);
    autosimx::backend::SimulationRepository repo;
    autosimx::backend::HttpWsServer server;

    // Try loading Scenario 08 (3D Intersection Monitor) for rich multi-vehicle demo
    const std::string scenariosDir = autosimx::scenario::ScenarioLoader::findScenariosDirectory(
        argc > 0 ? argv[0] : "");
    if (!scenariosDir.empty()) {
        std::string err;
        const std::string path = scenariosDir + "/08_3d_intersection_monitor.json";
        if (runner.loadScenarioFile(path, err)) {
            std::cout << "[AutoSimX Backend] Loaded scenario: " << path << "\n";
        }
    }

    // Stream live telemetry over WebSocket at ~15 Hz
    runner.setTelemetryCallback([&server, &runner](const nlohmann::json& snap) {
        if (server.wsClientCount() > 0) {
            nlohmann::json enriched = snap;
            enriched["sim_status"] = !runner.isRunning() ? "STOPPED" : (runner.isPaused() ? "PAUSED" : "RUNNING");
            server.broadcastWs(enriched.dump());
        }
    });

    runner.start();

    server.route("GET", "/api/health", [&runner](const auto&) {
        return jsonResp(200, {
            {"status", "ok"},
            {"running", runner.isRunning()},
            {"paused", runner.isPaused()},
            {"engine", "autosimx_core_cpp20"}
        });
    });

    server.route("POST", "/api/simulation/start", [&runner](const auto&) {
        runner.setPausedLive(false);
        runner.start();
        return jsonResp(200, {{"status", "started"}, {"running", true}, {"paused", false}});
    });

    server.route("POST", "/api/simulation/stop", [&runner](const auto&) {
        runner.setPausedLive(true);
        return jsonResp(200, {{"status", "paused"}, {"running", runner.isRunning()}, {"paused", true}});
    });

    server.route("POST", "/api/simulation/reset", [&runner, &repo](const auto&) {
        const auto snap = runner.latestSnapshot();
        repo.recordRun(autosimx::backend::SimulationRunRecord{
            .scenarioName = snap.value("scenario_name", "Unknown"),
            .terrain = snap.contains("environment") ? snap["environment"].value("terrain", "normal_road") : "normal_road",
            .weather = snap.contains("environment") ? snap["environment"].value("weather", "clear") : "clear",
            .durationS = snap.value("sim_time_s", 0.0),
            .activeVehicles = static_cast<std::uint32_t>(
                (snap.contains("egos") ? snap["egos"].size() : 1) +
                (snap.contains("traffic_vehicles") ? snap["traffic_vehicles"].size() : 0)),
            .collisions = snap.contains("risk_assessment")
                ? snap["risk_assessment"].value("collision_count", 0u) : 0u,
            .success = (snap.contains("risk_assessment")
                ? snap["risk_assessment"].value("collision_count", 0u) : 0u) == 0u
        });
        runner.reset();
        return jsonResp(200, {{"status", "reset"}, {"state", runner.latestSnapshot()}});
    });

    server.route("GET", "/api/simulation/state", [&runner](const auto&) {
        auto snap = runner.latestSnapshot();
        snap["sim_status"] = !runner.isRunning() ? "STOPPED" : (runner.isPaused() ? "PAUSED" : "RUNNING");
        return jsonResp(200, snap);
    });

    server.route("GET", "/api/dashboard/stats", [&runner, &repo](const auto&) {
        const auto snap = runner.latestSnapshot();
        const auto activeVehicles = static_cast<std::uint32_t>(
            (snap.contains("egos") ? snap["egos"].size() : 1) +
            (snap.contains("traffic_vehicles") ? snap["traffic_vehicles"].size() : 0));
        const auto collisions = snap.contains("risk_assessment")
            ? snap["risk_assessment"].value("collision_count", 0ULL) : 0ULL;
        const double durationS = snap.value("sim_time_s", 0.0);
        return jsonResp(200, repo.dashboardStats(activeVehicles, collisions, durationS));
    });

    server.route("GET", "/api/analytics/benchmarks", [](const auto&) {
        return jsonResp(200, autosimx::backend::BenchmarkService::runAll());
    });

    server.route("POST", "/api/obstacles", [&runner](const auto& req) {
        try {
            const auto j = nlohmann::json::parse(req.body);
            autosimx::world::StaticObstacle obs{};
            if (j.value("place_ahead", false)) {
                const auto snap = runner.latestSnapshot();
                const double aheadM = j.value("ahead_distance_m", 10.0);
                if (snap.contains("egos") && !snap["egos"].empty()) {
                    const auto& ego = snap["egos"][0];
                    const double ex = ego.value("x_m", 0.0);
                    const double ey = ego.value("y_m", 0.0);
                    const double eh = ego.value("heading_rad", 0.0);
                    obs.position = {ex + std::cos(eh) * aheadM, ey + std::sin(eh) * aheadM};
                    obs.heading = eh;
                } else {
                    obs.position = {aheadM, 0.0};
                }
            } else {
                obs.position = {j.value("x", 10.0), j.value("y", 0.0)};
                obs.heading = j.value("heading", 0.0);
            }
            obs.length = j.value("length", 2.2);
            obs.width = j.value("width", 1.8);
            obs.label = j.value("label", "Live-Obstacle");
            obs.type = autosimx::world::parseObstacleType(j.value("type", "rock"));
            const auto id = runner.addObstacleLive(obs);
            return jsonResp(201, {
                {"id", id},
                {"type", autosimx::world::obstacleTypeToString(obs.type)},
                {"x", obs.position.x},
                {"y", obs.position.y}
            });
        } catch (const std::exception& ex) {
            return jsonResp(400, {{"error", ex.what()}});
        }
    });

    server.route("POST", "/api/vehicles", [&runner](const auto& req) {
        try {
            const auto j = nlohmann::json::parse(req.body);
            const double x = j.value("x", -15.0);
            const double y = j.value("y", 6.0);
            const double heading = j.value("heading", 0.0);
            const double speed = j.value("speed", 5.5);
            const std::string label = j.value("label", "Live-Tractor");
            runner.addTrafficVehicleLive(x, y, heading, speed, label);
            return jsonResp(201, {{"status", "spawned"}, {"label", label}});
        } catch (const std::exception& ex) {
            return jsonResp(400, {{"error", ex.what()}});
        }
    });

    server.route("POST", "/api/environment", [&runner, &scenariosDir](const auto& req) {
        try {
            const auto j = nlohmann::json::parse(req.body);
            if (j.contains("terrain")) {
                const auto terrainStr = j.value("terrain", std::string("normal_road"));
                const auto terrain = autosimx::world::EnvironmentConditions::parseTerrain(terrainStr);
                runner.setTerrainLive(terrain);
                // Switch scenario smoothly when user jumps between Agricultural Field and Road modes
                if (!scenariosDir.empty() && j.value("switch_scenario", false)) {
                    std::string err;
                    if (terrain == autosimx::world::TerrainType::AgriculturalField) {
                        (void)runner.loadScenarioFile(scenariosDir + "/11_agricultural_field.json", err);
                        runner.setTerrainLive(terrain);
                    } else if (terrain == autosimx::world::TerrainType::NormalRoad) {
                        (void)runner.loadScenarioFile(scenariosDir + "/08_3d_intersection_monitor.json", err);
                        runner.setTerrainLive(terrain);
                    }
                }
            }
            if (j.contains("weather")) {
                runner.setWeatherLive(autosimx::world::EnvironmentConditions::parseWeather(
                    j.value("weather", std::string("clear"))));
            }
            auto snap = runner.latestSnapshot();
            snap["sim_status"] = !runner.isRunning() ? "STOPPED" : (runner.isPaused() ? "PAUSED" : "RUNNING");
            return jsonResp(200, {{"status", "updated"}, {"state", snap["environment"]}, {"snapshot", snap}});
        } catch (const std::exception& ex) {
            return jsonResp(400, {{"error", ex.what()}});
        }
    });

    if (!server.start(port)) {
        std::cerr << "[AutoSimX Backend] Failed to bind port " << port << "\n";
        runner.stop();
        return 1;
    }

    std::cout << "[AutoSimX Backend] HTTP + WebSocket server listening on http://localhost:" << port << "\n"
              << "  WS telemetry: ws://localhost:" << port << "/ws/telemetry\n"
              << "  REST state:   http://localhost:" << port << "/api/simulation/state\n"
              << "  Benchmarks:   http://localhost:" << port << "/api/analytics/benchmarks\n"
              << std::flush;

    while (!gStopRequested.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    server.stop();
    runner.stop();
    std::cout << "[AutoSimX Backend] Stopped cleanly.\n";
    return 0;
}
