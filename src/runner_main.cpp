#include "autosimx/analytics/AIStateExporter.hpp"
#include "autosimx/coordination/V2VCoordinator.hpp"
#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

volatile std::sig_atomic_t gSignalReceived = 0;

void handleStopSignal(int /*sig*/) {
    gSignalReceived = 1;
}

void printUsage(const char* progName) {
    std::cout
        << "Usage: " << progName << " [options] [scenario_json_path]\n"
        << "Options:\n"
        << "  --scenario PATH    Scenario JSON file (default: 08_3d_intersection_monitor.json)\n"
        << "  --max-steps N      Stop automatically after N fixed steps (50 steps = 1.0 s)\n"
        << "  --csv PATH         Output live telemetry CSV path (default: data/autosimx_live_log.csv)\n"
        << "  -h, --help         Show this help message\n";
}

std::string formatEgoSummary(const std::string& label,
                             const autosimx::core::MonitoredEgoInfo* ego) {
    if (ego == nullptr) {
        return label + "(none)";
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2)
        << label << "("
        << ego->state.x << ", "
        << ego->state.y << ", "
        << ego->state.speed << ", "
        << autosimx::coordination::V2VCoordinator::signalToString(ego->v2vSignal)
        << ")";
    return oss.str();
}

} // namespace

int main(int argc, char* argv[]) {
    std::string scenarioPath;
    std::string csvPath;
    std::uint64_t maxSteps = std::numeric_limits<std::uint64_t>::max();
    bool hasMaxSteps = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        }
        if (arg == "--scenario") {
            if (i + 1 >= argc) {
                std::cerr << "Error: --scenario requires a path argument.\n";
                return 1;
            }
            scenarioPath = argv[++i];
        } else if (arg == "--csv") {
            if (i + 1 >= argc) {
                std::cerr << "Error: --csv requires a file path argument.\n";
                return 1;
            }
            csvPath = argv[++i];
        } else if (arg == "--max-steps") {
            if (i + 1 >= argc) {
                std::cerr << "Error: --max-steps requires a positive integer.\n";
                return 1;
            }
            try {
                const long long parsed = std::stoll(argv[++i]);
                if (parsed <= 0) {
                    std::cerr << "Error: --max-steps must be strictly positive.\n";
                    return 1;
                }
                maxSteps = static_cast<std::uint64_t>(parsed);
                hasMaxSteps = true;
            } catch (...) {
                std::cerr << "Error: invalid integer passed to --max-steps.\n";
                return 1;
            }
        } else if (!arg.empty() && arg[0] != '-' && scenarioPath.empty()) {
            scenarioPath = arg;
        } else {
            std::cerr << "Error: unknown argument '" << arg << "'.\n";
            printUsage(argv[0]);
            return 1;
        }
    }

    const std::string exePath = (argc > 0 && argv[0] != nullptr) ? std::string(argv[0]) : std::string{};
    if (scenarioPath.empty()) {
        const std::string scenariosDir = autosimx::scenario::ScenarioLoader::findScenariosDirectory(exePath);
        if (scenariosDir.empty()) {
            std::cerr << "Error: could not locate assets/scenarios directory.\n";
            return 1;
        }
        scenarioPath = (std::filesystem::path(scenariosDir) / "08_3d_intersection_monitor.json").string();
    }

    std::string summaryJsonPath;
    if (csvPath.empty()) {
        const std::string dataDir = autosimx::analytics::AIStateExporter::findOrCreateDataDirectory(exePath);
        if (dataDir.empty()) {
            std::cerr << "Error: could not resolve writable data/ directory.\n";
            return 1;
        }
        csvPath = (std::filesystem::path(dataDir) / "autosimx_live_log.csv").string();
        summaryJsonPath = (std::filesystem::path(dataDir) / "autosimx_live_summary.json").string();
    } else {
        const std::filesystem::path csvParent = std::filesystem::path(csvPath).parent_path();
        if (!csvParent.empty()) {
            summaryJsonPath = (csvParent / "autosimx_live_summary.json").string();
        }
    }

    autosimx::core::SimulationEngine engine;
    const auto loadRes = autosimx::scenario::ScenarioLoader::loadFromFile(scenarioPath, engine.roadGraph());
    if (!loadRes.ok) {
        std::cerr << "Scenario load error: " << loadRes.errorMessage << "\n";
        return 1;
    }

    engine.loadScenario(loadRes.scenario);
    engine.setMode(autosimx::core::Mode::Autonomous);
    engine.setContinuousLoop(true);
    engine.resume();

    std::signal(SIGINT, handleStopSignal);
    std::signal(SIGTERM, handleStopSignal);

    const double dtSeconds = engine.config().timeStep;
    const auto stepDuration = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(dtSeconds)
    );
    const std::uint64_t stepsPerSecond = std::max<std::uint64_t>(
        1,
        static_cast<std::uint64_t>(std::llround(1.0 / dtSeconds))
    );

    std::cout << "[AutoSimX Runner] Scenario: " << loadRes.scenario.name
              << " | dt=" << dtSeconds << "s (" << stepsPerSecond << " Hz)"
              << " | ContinuousLoop=ON | Mode=Autonomous\n"
              << "[AutoSimX Runner] Live CSV: " << csvPath << "\n";
    if (hasMaxSteps) {
        std::cout << "[AutoSimX Runner] Running for " << maxSteps << " steps...\n";
    } else {
        std::cout << "[AutoSimX Runner] Running continuously (press Ctrl+C to stop)...\n";
    }
    std::cout.flush();

    auto nextWake = std::chrono::steady_clock::now() + stepDuration;

    while (gSignalReceived == 0 && engine.stepCount() < maxSteps) {
        engine.step();

        if (engine.stepCount() % stepsPerSecond == 0) {
            const auto egos = engine.monitoredEgos();
            const autosimx::core::MonitoredEgoInfo* egoRed = nullptr;
            const autosimx::core::MonitoredEgoInfo* egoBlue = nullptr;
            for (const auto& ego : egos) {
                if (ego.egoIndex == 0) {
                    egoRed = &ego;
                } else if (ego.egoIndex == 1) {
                    egoBlue = &ego;
                }
            }

            const auto& traffic = engine.trafficVehicles();
            double avgTrafficSpeed = 0.0;
            if (!traffic.empty()) {
                for (const auto& tv : traffic) {
                    avgTrafficSpeed += tv.state().speed;
                }
                avgTrafficSpeed /= static_cast<double>(traffic.size());
            }

            const auto csvRes = engine.metrics().exportVehicleLogCsv(csvPath);
            if (!csvRes.ok) {
                std::cerr << "[AutoSimX Runner] CSV flush warning: " << csvRes.errorMessage << "\n";
            }
            if (!summaryJsonPath.empty()) {
                (void)autosimx::analytics::AIStateExporter::exportSummaryJson(engine, summaryJsonPath);
            }

            std::cout << std::fixed << std::setprecision(2)
                      << "t=" << engine.simulationTime() << "s"
                      << " | " << formatEgoSummary("Ego-Red", egoRed)
                      << " | " << formatEgoSummary("Ego-Blue", egoBlue)
                      << " | TV avg_v=" << avgTrafficSpeed
                      << " | active_links=" << engine.monitoringLinks().size()
                      << " | collisions=" << engine.collisionCount()
                      << "\n";
            std::cout.flush();
        }

        const auto now = std::chrono::steady_clock::now();
        if (now < nextWake) {
            std::this_thread::sleep_for(nextWake - now);
        }
        nextWake += stepDuration;
    }

    const auto finalCsv = engine.metrics().exportVehicleLogCsv(csvPath);
    if (!finalCsv.ok) {
        std::cerr << "[AutoSimX Runner] Final CSV export error: " << finalCsv.errorMessage << "\n";
        return 1;
    }
    if (!summaryJsonPath.empty()) {
        (void)autosimx::analytics::AIStateExporter::exportSummaryJson(engine, summaryJsonPath);
    }

    std::cout << "[AutoSimX Runner] Stopped cleanly at t=" << std::fixed << std::setprecision(2)
              << engine.simulationTime() << "s (" << engine.stepCount() << " steps, "
              << engine.metrics().recordedVehicleRowCount() << " CSV telemetry rows written).\n";
    return 0;
}
