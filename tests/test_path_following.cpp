#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numbers>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using autosimx::core::PlannerStatus;
using autosimx::core::SimulationEngine;
using autosimx::coordination::V2VCoordinator;
using autosimx::scenario::ScenarioLoader;
using autosimx::world::Vec2;

std::string scenario08Path() {
    const std::string dir = ScenarioLoader::findScenariosDirectory();
    return (std::filesystem::path(dir) / "08_3d_intersection_monitor.json").string();
}

double distanceToPolyline(const Vec2& p, const std::vector<Vec2>& path) noexcept {
    if (path.empty()) {
        return std::numeric_limits<double>::infinity();
    }
    if (path.size() == 1) {
        return std::hypot(p.x - path.front().x, p.y - path.front().y);
    }

    double bestSq = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        const auto& a = path[i];
        const auto& b = path[i + 1];
        const double abx = b.x - a.x;
        const double aby = b.y - a.y;
        const double abLenSq = abx * abx + aby * aby;
        double t = 0.0;
        if (abLenSq > 1e-12) {
            t = std::clamp(((p.x - a.x) * abx + (p.y - a.y) * aby) / abLenSq, 0.0, 1.0);
        }
        const double px = a.x + t * abx;
        const double py = a.y + t * aby;
        const double dx = p.x - px;
        const double dy = p.y - py;
        bestSq = std::min(bestSq, dx * dx + dy * dy);
    }
    return std::sqrt(bestSq);
}

std::size_t nearestSegmentIndex(const Vec2& p, const std::vector<Vec2>& path) noexcept {
    if (path.size() < 2) {
        return 0;
    }
    std::size_t bestIdx = 0;
    double bestSq = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        const auto& a = path[i];
        const auto& b = path[i + 1];
        const double abx = b.x - a.x;
        const double aby = b.y - a.y;
        const double abLenSq = abx * abx + aby * aby;
        double t = 0.0;
        if (abLenSq > 1e-12) {
            t = std::clamp(((p.x - a.x) * abx + (p.y - a.y) * aby) / abLenSq, 0.0, 1.0);
        }
        const double px = a.x + t * abx;
        const double py = a.y + t * aby;
        const double dx = p.x - px;
        const double dy = p.y - py;
        if (dx * dx + dy * dy < bestSq) {
            bestSq = dx * dx + dy * dy;
            bestIdx = i;
        }
    }
    return bestIdx;
}

double wrapAngleDiff(double a, double b) noexcept {
    constexpr double kPi = std::numbers::pi;
    constexpr double kTwoPi = 2.0 * kPi;
    double d = std::fmod((a - b) + kPi, kTwoPi);
    if (d < 0.0) {
        d += kTwoPi;
    }
    return std::abs(d - kPi);
}

struct VehicleTracker {
    Vec2 prevPos{};
    double prevHeading{0.0};
    double totalDist{0.0};
    double maxCte{0.0};
    int zeroSpeedSteps{0};
    int maxZeroSpeedSteps{0};
    double maxStepJump{0.0};
    double maxStepHeadingFlipRad{0.0};
    bool initialized{false};
};

TEST(PathFollowingDiagnosticTest, AllSevenVehiclesTrackAssignedLanesFor1000Steps) {
    SimulationEngine engine;
    const auto loaded = ScenarioLoader::loadFromFile(scenario08Path(), engine.roadGraph());
    ASSERT_TRUE(loaded.ok) << loaded.errorMessage;
    engine.loadScenario(loaded.scenario);

    std::unordered_map<std::string, VehicleTracker> trackers;

    const auto logState = [&](int step) {
        std::cout << "[DIAG t=" << std::fixed << std::setprecision(1) << engine.simulationTime() << "s]\n";
        const auto egos = engine.monitoredEgos();
        for (const auto& ego : egos) {
            const auto& path = (ego.egoIndex == 0) ? engine.activeRoute().waypoints : ego.assignedPath;
            const std::size_t wpIdx = nearestSegmentIndex(Vec2{ego.state.x, ego.state.y}, path);
            const double hdgDeg = ego.state.heading * 180.0 / std::numbers::pi;
            const bool aeb = (ego.egoIndex == 0) && (engine.plannerStatus() == PlannerStatus::EmergencyBrake);
            std::cout << "  " << std::left << std::setw(10) << ego.label
                      << " pos=(" << std::setprecision(2) << ego.state.x << "," << ego.state.y << ")"
                      << " hdg=" << std::setprecision(1) << hdgDeg << "deg"
                      << " wp_idx=" << wpIdx
                      << " v=" << std::setprecision(2) << ego.state.speed
                      << " sig=" << V2VCoordinator::signalToString(ego.v2vSignal)
                      << " aeb=" << (aeb ? "1" : "0") << "\n";
        }
        for (const auto& tv : engine.trafficVehicles()) {
            const std::string lbl = tv.config().label;
            const std::size_t wpIdx = nearestSegmentIndex(Vec2{tv.state().x, tv.state().y}, tv.routeWaypoints());
            const double hdgDeg = tv.state().heading * 180.0 / std::numbers::pi;
            const auto v2vMsg = engine.v2vMessageFor(lbl);
            std::cout << "  " << std::left << std::setw(10) << lbl
                      << " pos=(" << std::setprecision(2) << tv.state().x << "," << tv.state().y << ")"
                      << " hdg=" << std::setprecision(1) << hdgDeg << "deg"
                      << " wp_idx=" << wpIdx
                      << " v=" << std::setprecision(2) << tv.state().speed
                      << " sig=" << (v2vMsg ? V2VCoordinator::signalToString(v2vMsg->signal) : "PROCEED")
                      << " aeb=0\n";
        }
        (void)step;
    };

    logState(0);

    for (int step = 1; step <= 1000; ++step) {
        engine.step();

        const auto recordVehicle = [&](const std::string& id,
                                       const autosimx::vehicle::VehicleState& st,
                                       const std::vector<Vec2>& path) {
            auto& tr = trackers[id];
            const Vec2 pos{st.x, st.y};
            const double cte = distanceToPolyline(pos, path);
            tr.maxCte = std::max(tr.maxCte, cte);

            if (tr.initialized) {
                const double jump = std::hypot(pos.x - tr.prevPos.x, pos.y - tr.prevPos.y);
                tr.totalDist += jump;
                tr.maxStepJump = std::max(tr.maxStepJump, jump);
                const double dHdg = wrapAngleDiff(st.heading, tr.prevHeading);
                tr.maxStepHeadingFlipRad = std::max(tr.maxStepHeadingFlipRad, dHdg);
            } else {
                tr.initialized = true;
            }
            tr.prevPos = pos;
            tr.prevHeading = st.heading;

            if (std::abs(st.speed) < 0.05) {
                ++tr.zeroSpeedSteps;
                tr.maxZeroSpeedSteps = std::max(tr.maxZeroSpeedSteps, tr.zeroSpeedSteps);
            } else {
                tr.zeroSpeedSteps = 0;
            }
        };

        const auto egos = engine.monitoredEgos();
        for (const auto& ego : egos) {
            const auto& path = (ego.egoIndex == 0) ? engine.activeRoute().waypoints : ego.assignedPath;
            recordVehicle(ego.label, ego.state, path);
        }
        for (const auto& tv : engine.trafficVehicles()) {
            recordVehicle(tv.config().label, tv.state(), tv.routeWaypoints());
        }

        if (step % 100 == 0) {
            logState(step);
        }
    }

    EXPECT_EQ(trackers.size(), 7U);
    for (const auto& [id, tr] : trackers) {
        EXPECT_GT(tr.totalDist, 15.0) << "Vehicle stalled: " << id;
        EXPECT_LT(tr.maxCte, 1.5) << "Vehicle left assigned lane: " << id;
        EXPECT_LE(tr.maxZeroSpeedSteps, 500) << "Vehicle frozen >10s: " << id;
        EXPECT_LT(tr.maxStepJump, 0.5) << "Vehicle teleported: " << id;
        EXPECT_LT(tr.maxStepHeadingFlipRad, 0.25) << "Vehicle flipped heading in one step: " << id;
    }
}

} // namespace
