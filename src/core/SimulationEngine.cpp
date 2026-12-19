#include "autosimx/core/SimulationEngine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace autosimx::core {

physics::BicycleParameters SimulationEngine::makeBicycleParameters(const SimulationConfig& config) noexcept {
    return physics::BicycleParameters{
        .wheelbase = config.wheelbase,
        .maxSpeed = config.maxSpeed,
        .maxReverseSpeed = config.maxReverseSpeed,
        .maxAcceleration = config.maxAcceleration,
        .maxDeceleration = config.maxDeceleration,
        .rollingDeceleration = config.rollingDeceleration,
        .maxSteeringAngle = config.maxSteeringAngle,
        .maxSteeringRate = config.maxSteeringRate
    };
}

control::PurePursuitConfig SimulationEngine::makePurePursuitConfig(const SimulationConfig& config) noexcept {
    return control::PurePursuitConfig{
        .wheelbase = config.wheelbase,
        .minLookAhead = config.minLookAhead,
        .maxLookAhead = config.maxLookAhead,
        .lookAheadGain = config.lookAheadGain,
        .maxSteeringAngle = config.maxSteeringAngle
    };
}

control::PIDConfig SimulationEngine::makePidConfig(const SimulationConfig& config) noexcept {
    return control::PIDConfig{
        .kp = 1.8,
        .ki = 0.25,
        .kd = 0.05,
        .minOutput = -config.maxDeceleration,
        .maxOutput = config.maxAcceleration,
        .maxIntegral = 8.0
    };
}

perception::VirtualSensorConfig SimulationEngine::makeSensorConfig(const SimulationConfig& config) noexcept {
    return perception::VirtualSensorConfig{
        .maxRange = config.sensorMaxRange,
        .fieldOfView = config.sensorFieldOfView,
        .rayCount = config.sensorRayCount
    };
}

planning::DWAConfig SimulationEngine::makeDwaConfig(const SimulationConfig& config) noexcept {
    planning::DWAConfig dwa{};
    dwa.vehicleLength = config.vehicleLength;
    dwa.vehicleWidth = config.vehicleWidth;
    dwa.safetyMargin = config.safetyMargin;
    dwa.maxCorridorDeviation = config.roadCorridorHalfWidth;
    return dwa;
}

safety::SafetyConfig SimulationEngine::makeSafetyConfig(const SimulationConfig& config) noexcept {
    safety::SafetyConfig safetyCfg{};
    safetyCfg.minClearance = config.safetyMargin;
    return safetyCfg;
}

SimulationEngine::SimulationEngine(SimulationConfig config)
    : config_(config),
      roadGraph_(world::RoadGraph::createDefaultNetwork()),
      bicycleModel_(makeBicycleParameters(config_)),
      purePursuit_(makePurePursuitConfig(config_)),
      speedPid_(makePidConfig(config_)),
      virtualSensor_(makeSensorConfig(config_)),
      dwaPlanner_(makeDwaConfig(config_)),
      collisionDetector_(makeSafetyConfig(config_)),
      vehicleState_(bicycleModel_.clampState(config_.initialVehicleState)) {
    if (!config_.isValid()) {
        throw std::invalid_argument("SimulationConfig contains invalid physical or timing parameters.");
    }
    metrics_.setInitialPosition(vehicleState_.x, vehicleState_.y);
    refreshSensorScan();
}

void SimulationEngine::step() {
    if (paused_) {
        return;
    }

    const auto stepStartTime = std::chrono::steady_clock::now();
    const double dt = config_.timeStep;
    const PlannerStatus prevPlannerStatus = plannerStatus_;
    const bool prevHoldingAtRed = holdingAtRedLight_;
    holdingAtRedLight_ = false;

    // 1. Evaluate V2V coordination across all vehicles & advance signals/traffic
    updateV2VCoordination(dt);

    for (auto& light : roadGraph_.trafficLightsMutable()) {
        light.update(dt);
    }

    updateSecondaryEgos(dt);

    const auto trafficSnapshot = trafficVehicles_;
    for (std::size_t i = 0; i < trafficVehicles_.size(); ++i) {
        const std::string tvId = trafficVehicles_[i].config().label.empty()
            ? ("Traffic-" + std::to_string(trafficVehicles_[i].id()))
            : trafficVehicles_[i].config().label;
        const auto v2vMsg = v2vMessageFor(tvId);
        const bool shouldYield = v2vMsg.has_value() && (v2vMsg->signal == coordination::V2VSignal::Yielding);
        trafficVehicles_[i].update(
            dt,
            roadGraph_,
            roadGraph_.trafficLights(),
            trafficSnapshot,
            vehicleState_,
            config_.vehicleLength,
            config_.vehicleWidth,
            shouldYield
        );
    }

    refreshSensorScan();
    const bool hasObsNow = !lastSensorScan_.detectedObstacles.empty();
    if (hasObsNow && !hadObstacleDetection_) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(1)
            << "Detected " << lastSensorScan_.detectedObstacles.size()
            << " obstacle(s); nearest at " << lastSensorScan_.detectedObstacles.front().distance << " m.";
        metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info, "VirtualSensor", oss.str());
    }
    hadObstacleDetection_ = hasObsNow;

    if (mode_ == Mode::Autonomous) {
        updateAutonomousControl(dt);
    } else {
        localTrajectory_.clear();
        plannerStatus_ = activeRoute_.found ? PlannerStatus::FollowingPath : PlannerStatus::NoRoute;
    }

    lastSafetyAssessment_ = collisionDetector_.evaluate(
        vehicleState_,
        config_.vehicleLength,
        config_.vehicleWidth,
        config_.maxDeceleration,
        roadGraph_.staticObstacles(),
        lastSensorScan_.detectedObstacles
    );

    if (!lastSafetyAssessment_.colliding) {
        const safety::OrientedBox egoBox = safety::OrientedBox::fromVehicleState(
            vehicleState_,
            config_.vehicleLength,
            config_.vehicleWidth
        );
        for (const auto& tv : trafficVehicles_) {
            const safety::OrientedBox tvBox = safety::OrientedBox::fromVehicleState(
                tv.state(),
                tv.config().length,
                tv.config().width
            );
            if (safety::CollisionDetector::intersects(egoBox, tvBox)) {
                lastSafetyAssessment_.colliding = true;
                lastSafetyAssessment_.emergencyBrakeRequired = true;
                lastSafetyAssessment_.minObstacleDistance = 0.0;
                lastSafetyAssessment_.hasObstacleDistance = true;
                break;
            }
        }
    }

    vehicle::ControlCommand effectiveCommand = controlCommand_;
    if (config_.emergencyBrakingEnabled &&
        lastSafetyAssessment_.emergencyBrakeRequired &&
        !lastSafetyAssessment_.colliding &&
        (plannerStatus_ != PlannerStatus::SafeStop || effectiveCommand.brake < 0.99)) {
        effectiveCommand.throttle = 0.0;
        effectiveCommand.brake = 1.0;
        if (plannerStatus_ != PlannerStatus::SafeStop) {
            plannerStatus_ = PlannerStatus::EmergencyBrake;
        }
        if (!wasEmergencyBraking_) {
            ++emergencyBrakeCount_;
            wasEmergencyBraking_ = true;
            metrics_.logEvent(simulationTime_, analytics::EventSeverity::Critical,
                              "Safety/AEB", "Emergency braking activated due to unsafe forward proximity.");
        }
    } else if (!lastSafetyAssessment_.emergencyBrakeRequired) {
        wasEmergencyBraking_ = false;
    }

    const vehicle::VehicleState candidateState = bicycleModel_.step(vehicleState_, effectiveCommand, dt);
    const safety::OrientedBox candidateBox = safety::OrientedBox::fromVehicleState(
        candidateState,
        config_.vehicleLength,
        config_.vehicleWidth
    );

    bool stepCollided = false;
    std::uint64_t hitObstacleId = 0;
    for (const auto& obs : roadGraph_.staticObstacles()) {
        if (safety::CollisionDetector::intersects(candidateBox, safety::OrientedBox::fromObstacle(obs))) {
            stepCollided = true;
            hitObstacleId = obs.id;
            break;
        }
    }
    if (!stepCollided) {
        for (const auto& tv : trafficVehicles_) {
            if (safety::CollisionDetector::intersects(
                    candidateBox,
                    safety::OrientedBox::fromVehicleState(tv.state(), tv.config().length, tv.config().width))) {
                stepCollided = true;
                hitObstacleId = 1'000'000ULL + tv.id();
                break;
            }
        }
    }

    if (stepCollided) {
        vehicleState_.speed = 0.0;
        vehicleState_.acceleration = 0.0;
        lastSafetyAssessment_.colliding = true;
        lastSafetyAssessment_.minObstacleDistance = 0.0;
        lastSafetyAssessment_.hasObstacleDistance = true;
        lastSafetyAssessment_.criticalObstacleId = hitObstacleId;
        plannerStatus_ = PlannerStatus::Collision;
        if (!inCollision_) {
            ++collisionCount_;
            inCollision_ = true;
            metrics_.logEvent(simulationTime_, analytics::EventSeverity::Critical,
                              "CollisionDetector", "OBB collision detected — vehicle motion halted.");
        }
    } else {
        // Preserve powertrain telemetry across kinematic step
        const double prevFuel = vehicleState_.fuelPercent;
        const double prevBattery = vehicleState_.batteryPercent;
        const double prevTemp = vehicleState_.engineTempC;
        const double prevDist = vehicleState_.distanceTraveledM;
        const double ds = std::hypot(candidateState.x - vehicleState_.x,
                                     candidateState.y - vehicleState_.y);

        vehicleState_ = candidateState;

        // Apply environment speed cap when non-default terrain/weather is active
        if (environment_.speedCapMultiplier < 0.999) {
            const double maxAllowed = config_.maxSpeed * environment_.speedCapMultiplier;
            if (vehicleState_.speed > maxAllowed) {
                vehicleState_.speed = maxAllowed;
            }
        }

        // Physical telemetry estimation (fuel burn, battery SOC, engine temperature)
        const double absSpeed = std::abs(vehicleState_.speed);
        const double throttleLoad = std::max(0.0, effectiveCommand.throttle);
        const double idleBurnPerSec = 0.015;
        const double driveBurnPerSec = (0.065 + 0.012 * absSpeed + 0.055 * throttleLoad) *
                                       environment_.fuelRateMultiplier;
        const double fuelDelta = (idleBurnPerSec + (absSpeed > 0.05 ? driveBurnPerSec : 0.0)) * dt;
        vehicleState_.fuelPercent = std::clamp(prevFuel - fuelDelta, 0.0, 100.0);

        const double batteryDrainPerSec = (0.012 + 0.005 * absSpeed) *
                                          (environment_.terrain == world::TerrainType::RoughTerrain ? 1.35 : 1.0);
        vehicleState_.batteryPercent = std::clamp(prevBattery - batteryDrainPerSec * dt, 0.0, 100.0);

        const double targetTempC = (absSpeed > 0.1 || throttleLoad > 0.1)
            ? std::clamp(88.0 + 1.15 * absSpeed + 6.0 * throttleLoad * environment_.fuelRateMultiplier, 75.0, 108.0)
            : 82.0;
        vehicleState_.engineTempC = prevTemp + (targetTempC - prevTemp) * std::min(1.0, dt * 0.45);
        vehicleState_.distanceTraveledM = prevDist + ds;

        inCollision_ = false;
    }

    refreshSensorScan();
    updateTrailAndLinks();

    // 6. Goal completion / continuous A* loop check
    if (mode_ == Mode::Autonomous &&
        targetStatus_ == TargetStatus::Driving &&
        activeRoute_.found &&
        !activeRoute_.waypoints.empty() &&
        !stepCollided) {
        const double dist = distanceToGoal();
        const std::size_t nWps = activeRoute_.waypoints.size();
        const bool isClosedLoop =
            (nWps >= 4) &&
            (std::hypot(activeRoute_.waypoints.front().x - activeRoute_.waypoints.back().x,
                        activeRoute_.waypoints.front().y - activeRoute_.waypoints.back().y) < 6.0);
        const bool nearFinalSegment =
            (nWps < 4) || (purePursuit_.closestSegmentIndex() + 2 >= nWps - 1);

        if (config_.continuousLoop && nearFinalSegment && dist <= std::max(config_.goalTolerance, 2.6)) {
            if (isClosedLoop) {
                purePursuit_.reset();
                targetStatus_ = TargetStatus::Driving;
                plannerStatus_ = PlannerStatus::FollowingPath;
                metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                                  "Navigation", primaryEgoLabel_ + " completed lap — wrapping seamlessly to waypoint 0.");
            } else {
                std::vector<world::Vec2> nextWps;
                std::string nextGoalName;
                if (replanContinuousRoute(vehicleState_, primaryContinuousRng_, nextWps, nextGoalName)) {
                    activeRoute_.waypoints = std::move(nextWps);
                    purePursuit_.reset();
                    speedPid_.reset();
                    targetStatus_ = TargetStatus::Driving;
                    plannerStatus_ = PlannerStatus::FollowingPath;
                    metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                                      "Navigation", primaryEgoLabel_ + " reached goal — replanned A* route to " + nextGoalName + ".");
                }
            }
        } else if (!isClosedLoop && dist <= config_.goalTolerance &&
                   std::abs(vehicleState_.speed) <= config_.stopSpeedTolerance) {
            vehicleState_.speed = 0.0;
            vehicleState_.acceleration = 0.0;
            controlCommand_ = vehicle::ControlCommand{.throttle = 0.0, .brake = 1.0, .targetSteeringAngle = 0.0};
            targetStatus_ = TargetStatus::DestinationReached;
            plannerStatus_ = PlannerStatus::DestinationReached;
            localTrajectory_.clear();
            lookAheadPoint_.reset();
        }
    }

    if (config_.continuousLoop && mode_ == Mode::Autonomous &&
        plannerStatus_ == PlannerStatus::SafeStop) {
        primarySafeStopTimer_ += dt;
        if (primarySafeStopTimer_ >= 3.5) {
            primarySafeStopTimer_ = 0.0;
            std::vector<world::Vec2> altWps;
            std::string altGoal;
            if (replanContinuousRoute(vehicleState_, primaryContinuousRng_, altWps, altGoal)) {
                activeRoute_.waypoints = std::move(altWps);
                purePursuit_.reset();
                speedPid_.reset();
                plannerStatus_ = PlannerStatus::FollowingPath;
                metrics_.logEvent(simulationTime_, analytics::EventSeverity::Warning,
                                  "V2VCoordinator", primaryEgoLabel_ + " rerouting via A* to " + altGoal + " after SafeStop.");
            }
        }
    } else {
        primarySafeStopTimer_ = 0.0;
    }

    ++stepCount_;
    simulationTime_ = static_cast<double>(stepCount_) * dt;

    if (holdingAtRedLight_ && !prevHoldingAtRed) {
        metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                          "TrafficSignal", "Stopping before red/yellow traffic light stop line.");
    }
    if (plannerStatus_ != prevPlannerStatus) {
        switch (plannerStatus_) {
        case PlannerStatus::AvoidingObstacle:
            metrics_.logEvent(simulationTime_, analytics::EventSeverity::Warning,
                              "DWAPlanner", "Obstacle within range — executing local avoidance.");
            break;
        case PlannerStatus::SafeStop:
            metrics_.logEvent(simulationTime_, analytics::EventSeverity::Warning,
                              "DWAPlanner", "No safe trajectory available — SafeStop engaged.");
            break;
        case PlannerStatus::DestinationReached:
            metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                              "Navigation", "Destination reached safely within tolerance.");
            break;
        default:
            break;
        }
    }

    const auto stepEndTime = std::chrono::steady_clock::now();
    const double stepDurationMs =
        std::chrono::duration<double, std::milli>(stepEndTime - stepStartTime).count();

    metrics_.recordStep(
        simulationTime_,
        vehicleState_,
        dt,
        crossTrackError(),
        stepDurationMs,
        targetStatus_ == TargetStatus::DestinationReached,
        collisionCount_,
        emergencyBrakeCount_
    );

    // Sample all vehicles at 10 Hz (every 5 steps at 50 Hz) for AI-ready CSV export
    if (stepCount_ % 5 == 0) {
        const auto statusToStr = [](PlannerStatus ps) -> std::string {
            switch (ps) {
            case PlannerStatus::NoRoute:            return "NoRoute";
            case PlannerStatus::FollowingPath:      return "FollowingPath";
            case PlannerStatus::AvoidingObstacle:   return "AvoidingObstacle";
            case PlannerStatus::SafeStop:           return "SafeStop";
            case PlannerStatus::EmergencyBrake:     return "EmergencyBrake";
            case PlannerStatus::Collision:          return "Collision";
            case PlannerStatus::DestinationReached: return "DestinationReached";
            }
            return "Unknown";
        };
        const auto tvBehaviorToStr = [](traffic::TrafficBehaviorState bs) -> std::string {
            switch (bs) {
            case traffic::TrafficBehaviorState::FollowLane:           return "FollowLane";
            case traffic::TrafficBehaviorState::MaintainSafeDistance: return "MaintainSafeDistance";
            case traffic::TrafficBehaviorState::StopAtRedLight:       return "StopAtRedLight";
            case traffic::TrafficBehaviorState::ProceedAtGreenLight:  return "ProceedAtGreenLight";
            case traffic::TrafficBehaviorState::TurnAtIntersection:   return "TurnAtIntersection";
            }
            return "Unknown";
        };

        const auto egos = monitoredEgos();
        const auto nearestObsDist = [&](std::size_t selfIdx, bool isTraffic,
                                        const vehicle::VehicleState& s, double len, double wid) -> double {
            const safety::OrientedBox selfBox = safety::OrientedBox::fromVehicleState(s, len, wid);
            double best = 999.0;
            for (const auto& obs : roadGraph_.staticObstacles()) {
                best = std::min(best, safety::CollisionDetector::distanceBetween(
                    selfBox, safety::OrientedBox::fromObstacle(obs)));
            }
            for (std::size_t ei = 0; ei < egos.size(); ++ei) {
                if (!isTraffic && ei == selfIdx) continue;
                best = std::min(best, safety::CollisionDetector::distanceBetween(
                    selfBox, safety::OrientedBox::fromVehicleState(egos[ei].state, config_.vehicleLength, config_.vehicleWidth)));
            }
            for (std::size_t ti = 0; ti < trafficVehicles_.size(); ++ti) {
                if (isTraffic && ti == selfIdx) continue;
                const auto& otv = trafficVehicles_[ti];
                best = std::min(best, safety::CollisionDetector::distanceBetween(
                    selfBox, safety::OrientedBox::fromVehicleState(otv.state(), otv.config().length, otv.config().width)));
            }
            return best;
        };

        for (std::size_t ei = 0; ei < egos.size(); ++ei) {
            std::size_t linkCount = 0;
            for (const auto& l : monitoringLinks_) {
                if (l.egoIndex == ei) ++linkCount;
            }
            const double nearest = nearestObsDist(ei, false, egos[ei].state, config_.vehicleLength, config_.vehicleWidth);
            const bool isPrimary = (ei == 0);
            const auto v2vMsg = v2vMessageFor(egos[ei].label);
            metrics_.recordVehicleTelemetry(analytics::VehicleTelemetryRecord{
                .simTimeSeconds = simulationTime_,
                .vehicleId = egos[ei].label,
                .role = "Ego",
                .x = egos[ei].state.x,
                .y = egos[ei].state.y,
                .headingRad = egos[ei].state.heading,
                .speedMps = egos[ei].state.speed,
                .accelMps2 = egos[ei].state.acceleration,
                .plannerStatus = statusToStr(egos[ei].plannerStatus),
                .v2vSignal = v2vMsg.has_value() ? coordination::V2VCoordinator::signalToString(v2vMsg->signal) : "PROCEED",
                .yieldToId = v2vMsg.has_value() ? v2vMsg->yieldToId : std::string{},
                .activeLinksCount = linkCount,
                .nearestObstacleDistM = nearest,
                .collisionFlag = isPrimary ? lastSafetyAssessment_.colliding : (nearest <= 0.0),
                .aebActive = isPrimary && (plannerStatus_ == PlannerStatus::EmergencyBrake)
            });
        }

        for (std::size_t ti = 0; ti < trafficVehicles_.size(); ++ti) {
            const auto& tv = trafficVehicles_[ti];
            std::size_t linkCount = 0;
            for (const auto& l : monitoringLinks_) {
                if (l.targetTrafficId == tv.id()) ++linkCount;
            }
            const std::string tvLbl = tv.config().label.empty()
                ? ("Traffic-" + std::to_string(tv.id()))
                : tv.config().label;
            const auto v2vMsg = v2vMessageFor(tvLbl);
            const double nearest = nearestObsDist(ti, true, tv.state(), tv.config().length, tv.config().width);
            metrics_.recordVehicleTelemetry(analytics::VehicleTelemetryRecord{
                .simTimeSeconds = simulationTime_,
                .vehicleId = tvLbl,
                .role = "Traffic",
                .x = tv.state().x,
                .y = tv.state().y,
                .headingRad = tv.state().heading,
                .speedMps = tv.state().speed,
                .accelMps2 = tv.state().acceleration,
                .plannerStatus = tvBehaviorToStr(tv.behaviorState()),
                .v2vSignal = v2vMsg.has_value() ? coordination::V2VCoordinator::signalToString(v2vMsg->signal) : "PROCEED",
                .yieldToId = v2vMsg.has_value() ? v2vMsg->yieldToId : std::string{},
                .activeLinksCount = linkCount,
                .nearestObstacleDistM = nearest,
                .collisionFlag = (nearest <= 0.0),
                .aebActive = false
            });
        }
    }
}

void SimulationEngine::advance(double elapsedSeconds) {
    if (paused_ || elapsedSeconds <= 0.0) {
        return;
    }

    const double clampedReal = std::min(elapsedSeconds, config_.maxAccumulatedTime);
    accumulator_ += clampedReal * speedMultiplier_;

    while (accumulator_ + 1e-12 >= config_.timeStep) {
        step();
        accumulator_ -= config_.timeStep;
        if (accumulator_ < 0.0) {
            accumulator_ = 0.0;
        }
    }
}

void SimulationEngine::setControlCommand(const vehicle::ControlCommand& command) noexcept {
    controlCommand_ = command;
}

void SimulationEngine::setEnvironment(const world::EnvironmentConditions& env) noexcept {
    environment_ = env;
}

void SimulationEngine::setTerrain(world::TerrainType terrain) noexcept {
    environment_ = world::EnvironmentConditions::from(terrain, environment_.weather);
    metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                      "Environment", std::string("Terrain changed to ") + world::EnvironmentConditions::terrainToString(terrain) + ".");
}

void SimulationEngine::setWeather(world::WeatherType weather) noexcept {
    environment_ = world::EnvironmentConditions::from(environment_.terrain, weather);
    metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                      "Environment", std::string("Weather changed to ") + world::EnvironmentConditions::weatherToString(weather) + ".");
}

planning::RouteResult SimulationEngine::recalculateRoute(world::NodeId goal) {
    planning::RouteResult result{};
    const auto& nodes = roadGraph_.nodes();
    if (nodes.empty() || !roadGraph_.hasNode(goal)) {
        result.errorMessage = "Cannot recalculate route: invalid graph or goal node.";
        return result;
    }
    world::NodeId nearest = 0;
    double bestDist = std::numeric_limits<double>::infinity();
    for (const auto& n : nodes) {
        const double d = std::hypot(n.position.x - vehicleState_.x, n.position.y - vehicleState_.y);
        if (d < bestDist) {
            bestDist = d;
            nearest = n.id;
        }
    }
    result = planRoute(nearest, goal, false);
    if (result.found) {
        ++recalculationCount_;
        metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                          "Navigation", "Dynamic route recalculated from node " + std::to_string(nearest) +
                          " to node " + std::to_string(goal) + ".");
    }
    return result;
}

std::uint64_t SimulationEngine::recalculationCount() const noexcept {
    return recalculationCount_;
}

const world::EnvironmentConditions& SimulationEngine::environment() const noexcept {
    return environment_;
}

const world::GeoCoordinateMapper& SimulationEngine::geoMapper() const noexcept {
    return geoMapper_;
}

void SimulationEngine::setMode(Mode mode) noexcept {
    if (mode_ == mode) {
        return;
    }
    mode_ = mode;
    speedPid_.reset();
    localTrajectory_.clear();
    if (mode_ == Mode::Manual) {
        lookAheadPoint_.reset();
        plannerStatus_ = activeRoute_.found ? PlannerStatus::FollowingPath : PlannerStatus::NoRoute;
        metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                          "Engine", "Switched to Manual driving mode.");
    } else if (!activeRoute_.found || activeRoute_.waypoints.empty()) {
        targetStatus_ = TargetStatus::NoRoute;
        plannerStatus_ = PlannerStatus::NoRoute;
    } else if (distanceToGoal() <= config_.goalTolerance &&
               std::abs(vehicleState_.speed) <= config_.stopSpeedTolerance) {
        targetStatus_ = TargetStatus::DestinationReached;
        plannerStatus_ = PlannerStatus::DestinationReached;
    } else {
        targetStatus_ = TargetStatus::Driving;
        plannerStatus_ = PlannerStatus::FollowingPath;
        metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                          "Engine", "Switched to Autonomous driving mode.");
    }
}

void SimulationEngine::setEmergencyBrakingEnabled(bool enabled) noexcept {
    config_.emergencyBrakingEnabled = enabled;
    if (!enabled) {
        wasEmergencyBraking_ = false;
    }
}

void SimulationEngine::setSpeedMultiplier(double multiplier) noexcept {
    speedMultiplier_ = std::clamp(multiplier, 0.25, 4.0);
}

void SimulationEngine::setContinuousLoop(bool enabled) noexcept {
    config_.continuousLoop = enabled;
}

void SimulationEngine::clearEventLog() noexcept {
    metrics_.clearEventLog();
}

void SimulationEngine::setRoadGraph(world::RoadGraph graph) {
    roadGraph_ = std::move(graph);
    loadedScenario_.reset();
    trafficVehicles_.clear();
    secondaryEgos_.clear();
    primaryTrailHistory_.clear();
    primaryPredictedCurve_.clear();
    monitoringLinks_.clear();
    activeRoute_ = {};
    localTrajectory_.clear();
    lookAheadPoint_.reset();
    speedPid_.reset();
    purePursuit_.reset();
    targetStatus_ = TargetStatus::NoRoute;
    plannerStatus_ = PlannerStatus::NoRoute;
    metrics_.reset();
    metrics_.setInitialPosition(vehicleState_.x, vehicleState_.y);
    refreshSensorScan();
}

void SimulationEngine::loadScenario(const scenario::ScenarioDefinition& scenario) {
    loadedScenario_ = scenario;
    applyScenarioInternal(scenario);
}

void SimulationEngine::clearScenario() noexcept {
    loadedScenario_.reset();
    reset();
}

void SimulationEngine::applyScenarioInternal(const scenario::ScenarioDefinition& scenario) {
    config_.timeStep = scenario.timeStep;
    config_.emergencyBrakingEnabled = scenario.emergencyBrakingEnabled;
    config_.cruiseSpeed = scenario.ego.cruiseSpeed;
    config_.continuousLoop = scenario.continuousLoop;
    scenarioSeed_ = scenario.seed;
    primaryEgoLabel_ = scenario.ego.label.empty() ? "Ego-Red" : scenario.ego.label;
    primaryContinuousRng_.seed(scenarioSeed_ + 101U);
    primarySafeStopTimer_ = 0.0;

    roadGraph_.clearStaticObstacles();
    roadGraph_.clearTrafficLights();
    trafficVehicles_.clear();
    secondaryEgos_.clear();
    primaryTrailHistory_.clear();
    primaryPredictedCurve_.clear();
    monitoringLinks_.clear();
    v2vMessages_.clear();
    prevV2VSignals_.clear();
    v2vCoordinator_.reset();

    for (const auto& obs : scenario.staticObstacles) {
        roadGraph_.addStaticObstacle(obs);
    }
    for (const auto& lightCfg : scenario.trafficLights) {
        roadGraph_.addTrafficLight(lightCfg);
    }
    for (const auto& tvCfg : scenario.trafficVehicles) {
        trafficVehicles_.emplace_back(tvCfg, roadGraph_);
    }

    speedPid_.reset();
    purePursuit_.reset();
    localTrajectory_.clear();
    primaryTrailHistory_.clear();
    primaryPredictedCurve_.clear();
    lookAheadPoint_.reset();
    activeRoute_ = {};
    controlCommand_ = {};
    accumulator_ = 0.0;
    simulationTime_ = 0.0;
    stepCount_ = 0;
    emergencyBrakeCount_ = 0;
    collisionCount_ = 0;
    wasEmergencyBraking_ = false;
    inCollision_ = false;
    hadObstacleDetection_ = false;
    holdingAtRedLight_ = false;
    lastSafetyAssessment_ = {};
    metrics_.reset();

    if (!scenario.ego.waypoints.empty()) {
        activeRoute_.found = true;
        activeRoute_.waypoints = scenario.ego.waypoints;
        activeRoute_.totalDistance = 0.0;
        for (std::size_t i = 0; i + 1 < activeRoute_.waypoints.size(); ++i) {
            activeRoute_.totalDistance += std::hypot(
                activeRoute_.waypoints[i + 1].x - activeRoute_.waypoints[i].x,
                activeRoute_.waypoints[i + 1].y - activeRoute_.waypoints[i].y
            );
        }
        if (!scenario.ego.initialState.has_value()) {
            vehicle::VehicleState startState{};
            startState.x = activeRoute_.waypoints.front().x;
            startState.y = activeRoute_.waypoints.front().y;
            if (activeRoute_.waypoints.size() >= 2) {
                startState.heading = std::atan2(
                    activeRoute_.waypoints[1].y - activeRoute_.waypoints[0].y,
                    activeRoute_.waypoints[1].x - activeRoute_.waypoints[0].x
                );
            }
            vehicleState_ = bicycleModel_.clampState(startState);
        }
        targetStatus_ = TargetStatus::Driving;
        plannerStatus_ = PlannerStatus::FollowingPath;
    } else if (scenario.ego.startNode.has_value() && scenario.ego.goalNode.has_value()) {
        const auto routeRes = planRoute(*scenario.ego.startNode, *scenario.ego.goalNode, !scenario.ego.initialState.has_value());
        (void)routeRes;
    }

    if (scenario.ego.initialState.has_value()) {
        vehicleState_ = bicycleModel_.clampState(*scenario.ego.initialState);
        metrics_.setInitialPosition(vehicleState_.x, vehicleState_.y);
    } else if (!scenario.ego.startNode.has_value() && scenario.ego.waypoints.empty()) {
        vehicleState_ = bicycleModel_.clampState(config_.initialVehicleState);
        metrics_.setInitialPosition(vehicleState_.x, vehicleState_.y);
    } else {
        metrics_.setInitialPosition(vehicleState_.x, vehicleState_.y);
    }

    // Initialize secondary ego vehicles (e.g., Ego-Blue)
    for (const auto& secCfg : scenario.secondaryEgos) {
        SecondaryEgoAgent sec{
            .label = secCfg.label.empty() ? "Ego-Blue" : secCfg.label,
            .state = {},
            .cruiseSpeed = secCfg.cruiseSpeed,
            .waypoints = secCfg.waypoints,
            .trailHistory = {},
            .predictedCurve = {},
            .purePursuit = control::PurePursuitController(makePurePursuitConfig(config_)),
            .speedPid = control::PIDController(makePidConfig(config_)),
            .plannerStatus = PlannerStatus::FollowingPath,
            .v2vSignal = coordination::V2VSignal::Proceed,
            .yieldToId = {},
            .rng = std::mt19937(scenarioSeed_ + 202U + static_cast<std::uint32_t>(secondaryEgos_.size())),
            .destinationReached = false
        };
        if (sec.waypoints.empty() && secCfg.startNode.has_value() && secCfg.goalNode.has_value()) {
            const auto route = planner_.plan(roadGraph_, *secCfg.startNode, *secCfg.goalNode);
            if (route.found) {
                sec.waypoints = route.waypoints;
            }
        }
        if (secCfg.initialState.has_value()) {
            sec.state = bicycleModel_.clampState(*secCfg.initialState);
        } else if (!sec.waypoints.empty()) {
            vehicle::VehicleState s{};
            s.x = sec.waypoints.front().x;
            s.y = sec.waypoints.front().y;
            if (sec.waypoints.size() >= 2) {
                s.heading = std::atan2(sec.waypoints[1].y - sec.waypoints[0].y,
                                       sec.waypoints[1].x - sec.waypoints[0].x);
            }
            sec.state = bicycleModel_.clampState(s);
        }
        if (sec.waypoints.size() < 2) {
            sec.plannerStatus = PlannerStatus::NoRoute;
        }
        secondaryEgos_.push_back(std::move(sec));
    }

    mode_ = scenario.initialMode;
    if (mode_ == Mode::Manual) {
        plannerStatus_ = activeRoute_.found ? PlannerStatus::FollowingPath : PlannerStatus::NoRoute;
    } else if (!activeRoute_.found) {
        targetStatus_ = TargetStatus::NoRoute;
        plannerStatus_ = PlannerStatus::NoRoute;
    }

    metrics_.logEvent(0.0, analytics::EventSeverity::Info,
                      "ScenarioLoader", "Loaded scenario: " + scenario.name);
    refreshSensorScan();
    updateTrailAndLinks();
    updateV2VCoordination(0.0);
}

std::uint64_t SimulationEngine::addStaticObstacle(const world::StaticObstacle& obstacle) {
    const std::uint64_t id = roadGraph_.addStaticObstacle(obstacle);
    refreshSensorScan();
    return id;
}

void SimulationEngine::clearStaticObstacles() noexcept {
    roadGraph_.clearStaticObstacles();
    inCollision_ = false;
    wasEmergencyBraking_ = false;
    hadObstacleDetection_ = false;
    refreshSensorScan();
}

void SimulationEngine::applyObstaclePreset(world::ObstaclePreset preset) {
    roadGraph_.applyObstaclePreset(preset);
    inCollision_ = false;
    wasEmergencyBraking_ = false;
    hadObstacleDetection_ = false;
    refreshSensorScan();
}

std::uint64_t SimulationEngine::addTrafficLight(world::TrafficLightConfig lightConfig) {
    return roadGraph_.addTrafficLight(std::move(lightConfig));
}

void SimulationEngine::addTrafficVehicle(traffic::TrafficVehicleConfig vehicleConfig) {
    trafficVehicles_.emplace_back(std::move(vehicleConfig), roadGraph_);
    refreshSensorScan();
}

planning::RouteResult SimulationEngine::planRoute(world::NodeId start,
                                                  world::NodeId goal,
                                                  bool placeVehicleAtStart) {
    const auto planStart = std::chrono::steady_clock::now();
    planning::RouteResult result = planner_.plan(roadGraph_, start, goal);
    const auto planEnd = std::chrono::steady_clock::now();
    const double planMs = std::chrono::duration<double, std::milli>(planEnd - planStart).count();

    speedPid_.reset();
    purePursuit_.reset();
    localTrajectory_.clear();
    primaryTrailHistory_.clear();
    primaryPredictedCurve_.clear();
    lookAheadPoint_.reset();
    wasEmergencyBraking_ = false;
    inCollision_ = false;
    holdingAtRedLight_ = false;

    metrics_.recordRoutePlan(planMs, result.found, result.waypoints.size(), result.totalDistance);

    if (!result.found || result.waypoints.empty()) {
        activeRoute_ = {};
        targetStatus_ = TargetStatus::NoRoute;
        plannerStatus_ = PlannerStatus::NoRoute;
        return result;
    }

    activeRoute_ = result;
    if (placeVehicleAtStart) {
        vehicle::VehicleState startState{};
        startState.x = result.waypoints.front().x;
        startState.y = result.waypoints.front().y;
        startState.speed = 0.0;
        startState.steeringAngle = 0.0;
        startState.acceleration = 0.0;
        if (result.waypoints.size() >= 2) {
            const double dx = result.waypoints[1].x - result.waypoints[0].x;
            const double dy = result.waypoints[1].y - result.waypoints[0].y;
            startState.heading = std::atan2(dy, dx);
        }
        vehicleState_ = bicycleModel_.clampState(startState);
        metrics_.setInitialPosition(vehicleState_.x, vehicleState_.y);
    }

    refreshSensorScan();
    mode_ = Mode::Autonomous;
    if (result.waypoints.size() < 2 ||
        (distanceToGoal() <= config_.goalTolerance &&
         std::abs(vehicleState_.speed) <= config_.stopSpeedTolerance)) {
        targetStatus_ = TargetStatus::DestinationReached;
        plannerStatus_ = PlannerStatus::DestinationReached;
        controlCommand_ = vehicle::ControlCommand{.throttle = 0.0, .brake = 1.0, .targetSteeringAngle = 0.0};
    } else {
        targetStatus_ = TargetStatus::Driving;
        plannerStatus_ = PlannerStatus::FollowingPath;
        controlCommand_ = {};
    }

    updateTrailAndLinks();
    return result;
}

void SimulationEngine::pause() noexcept {
    paused_ = true;
}

void SimulationEngine::resume() noexcept {
    paused_ = false;
}

void SimulationEngine::togglePause() noexcept {
    paused_ = !paused_;
}

void SimulationEngine::reset() noexcept {
    if (loadedScenario_.has_value()) {
        applyScenarioInternal(*loadedScenario_);
        return;
    }

    roadGraph_.clearStaticObstacles();
    roadGraph_.clearTrafficLights();
    trafficVehicles_.clear();
    secondaryEgos_.clear();
    primaryTrailHistory_.clear();
    primaryPredictedCurve_.clear();
    monitoringLinks_.clear();
    v2vMessages_.clear();
    prevV2VSignals_.clear();
    v2vCoordinator_.reset();
    primarySafeStopTimer_ = 0.0;
    vehicleState_ = bicycleModel_.clampState(config_.initialVehicleState);
    controlCommand_ = {};
    activeRoute_ = {};
    localTrajectory_.clear();
    lookAheadPoint_.reset();
    speedPid_.reset();
    purePursuit_.reset();
    mode_ = Mode::Manual;
    targetStatus_ = TargetStatus::NoRoute;
    plannerStatus_ = PlannerStatus::NoRoute;
    accumulator_ = 0.0;
    simulationTime_ = 0.0;
    stepCount_ = 0;
    emergencyBrakeCount_ = 0;
    collisionCount_ = 0;
    wasEmergencyBraking_ = false;
    inCollision_ = false;
    hadObstacleDetection_ = false;
    holdingAtRedLight_ = false;
    lastSafetyAssessment_ = {};
    metrics_.reset();
    metrics_.setInitialPosition(vehicleState_.x, vehicleState_.y);
    refreshSensorScan();
}

bool SimulationEngine::isPaused() const noexcept {
    return paused_;
}

Mode SimulationEngine::mode() const noexcept {
    return mode_;
}

TargetStatus SimulationEngine::targetStatus() const noexcept {
    return targetStatus_;
}

PlannerStatus SimulationEngine::plannerStatus() const noexcept {
    return plannerStatus_;
}

double SimulationEngine::simulationTime() const noexcept {
    return simulationTime_;
}

std::uint64_t SimulationEngine::stepCount() const noexcept {
    return stepCount_;
}

std::uint64_t SimulationEngine::emergencyBrakeCount() const noexcept {
    return emergencyBrakeCount_;
}

std::uint64_t SimulationEngine::collisionCount() const noexcept {
    return collisionCount_;
}

std::uint32_t SimulationEngine::scenarioSeed() const noexcept {
    return scenarioSeed_;
}

double SimulationEngine::speedMultiplier() const noexcept {
    return speedMultiplier_;
}

bool SimulationEngine::continuousLoop() const noexcept {
    return config_.continuousLoop;
}

const SimulationConfig& SimulationEngine::config() const noexcept {
    return config_;
}

const vehicle::VehicleState& SimulationEngine::vehicleState() const noexcept {
    return vehicleState_;
}

const vehicle::ControlCommand& SimulationEngine::controlCommand() const noexcept {
    return controlCommand_;
}

const world::RoadGraph& SimulationEngine::roadGraph() const noexcept {
    return roadGraph_;
}

const planning::RouteResult& SimulationEngine::activeRoute() const noexcept {
    return activeRoute_;
}

const perception::SensorScan& SimulationEngine::lastSensorScan() const noexcept {
    return lastSensorScan_;
}

const safety::SafetyAssessment& SimulationEngine::lastSafetyAssessment() const noexcept {
    return lastSafetyAssessment_;
}

const std::vector<world::Vec2>& SimulationEngine::localTrajectory() const noexcept {
    return localTrajectory_;
}

const std::vector<traffic::TrafficVehicle>& SimulationEngine::trafficVehicles() const noexcept {
    return trafficVehicles_;
}

const std::optional<scenario::ScenarioDefinition>& SimulationEngine::loadedScenario() const noexcept {
    return loadedScenario_;
}

const analytics::MetricsCollector& SimulationEngine::metrics() const noexcept {
    return metrics_;
}

std::vector<MonitoredEgoInfo> SimulationEngine::monitoredEgos() const {
    std::vector<MonitoredEgoInfo> result;
    result.reserve(1 + secondaryEgos_.size());

    std::vector<world::Vec2> primaryCombined = primaryTrailHistory_;
    primaryCombined.insert(primaryCombined.end(), primaryPredictedCurve_.begin(), primaryPredictedCurve_.end());
    const auto primaryV2V = v2vMessageFor(primaryEgoLabel_);
    result.push_back(MonitoredEgoInfo{
        .egoIndex = 0,
        .label = primaryEgoLabel_,
        .state = vehicleState_,
        .trajectory = std::move(primaryCombined),
        .assignedPath = activeRoute_.waypoints,
        .trailHistory = primaryTrailHistory_,
        .plannerStatus = plannerStatus_,
        .v2vSignal = primaryV2V.has_value() ? primaryV2V->signal : coordination::V2VSignal::Proceed,
        .yieldToId = primaryV2V.has_value() ? primaryV2V->yieldToId : std::string{}
    });

    for (std::size_t i = 0; i < secondaryEgos_.size(); ++i) {
        const auto& sec = secondaryEgos_[i];
        std::vector<world::Vec2> combined = sec.trailHistory;
        combined.insert(combined.end(), sec.predictedCurve.begin(), sec.predictedCurve.end());
        result.push_back(MonitoredEgoInfo{
            .egoIndex = i + 1,
            .label = sec.label,
            .state = sec.state,
            .trajectory = std::move(combined),
            .assignedPath = sec.waypoints,
            .trailHistory = sec.trailHistory,
            .plannerStatus = sec.plannerStatus,
            .v2vSignal = sec.v2vSignal,
            .yieldToId = sec.yieldToId
        });
    }
    return result;
}

const std::vector<MonitoringLink>& SimulationEngine::monitoringLinks() const noexcept {
    return monitoringLinks_;
}

const std::vector<coordination::V2VBroadcastMessage>& SimulationEngine::v2vMessages() const noexcept {
    return v2vMessages_;
}

std::optional<coordination::V2VBroadcastMessage> SimulationEngine::v2vMessageFor(const std::string& vehicleId) const {
    for (const auto& msg : v2vMessages_) {
        if (msg.vehicleId == vehicleId) {
            return msg;
        }
    }
    return std::nullopt;
}

std::size_t SimulationEngine::egoCount() const noexcept {
    return 1 + secondaryEgos_.size();
}

std::optional<world::Vec2> SimulationEngine::lookAheadPoint() const noexcept {
    return lookAheadPoint_;
}

double SimulationEngine::distanceToGoal() const noexcept {
    if (!activeRoute_.found || activeRoute_.waypoints.empty()) {
        return 0.0;
    }
    const world::Vec2& goal = activeRoute_.waypoints.back();
    return std::hypot(goal.x - vehicleState_.x, goal.y - vehicleState_.y);
}

double SimulationEngine::crossTrackError() const noexcept {
    const auto& pts = activeRoute_.waypoints;
    if (!activeRoute_.found || pts.empty()) {
        return 0.0;
    }
    if (pts.size() == 1) {
        return std::hypot(vehicleState_.x - pts.front().x, vehicleState_.y - pts.front().y);
    }

    double bestSq = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        const auto& a = pts[i];
        const auto& b = pts[i + 1];
        const double abx = b.x - a.x;
        const double aby = b.y - a.y;
        const double abLenSq = abx * abx + aby * aby;
        double t = 0.0;
        if (abLenSq > 1e-12) {
            t = std::clamp(
                ((vehicleState_.x - a.x) * abx + (vehicleState_.y - a.y) * aby) / abLenSq,
                0.0,
                1.0
            );
        }
        const double px = a.x + t * abx;
        const double py = a.y + t * aby;
        const double dx = vehicleState_.x - px;
        const double dy = vehicleState_.y - py;
        bestSq = std::min(bestSq, dx * dx + dy * dy);
    }
    return std::sqrt(bestSq);
}

std::vector<vehicle::VehicleState> SimulationEngine::collectTrafficStates() const {
    std::vector<vehicle::VehicleState> states;
    states.reserve(trafficVehicles_.size());
    for (const auto& tv : trafficVehicles_) {
        states.push_back(tv.state());
    }
    return states;
}

void SimulationEngine::refreshSensorScan() {
    lastSensorScan_ = virtualSensor_.scan(
        vehicleState_,
        roadGraph_.staticObstacles(),
        collectTrafficStates(),
        4.4,
        1.9
    );
}

double SimulationEngine::computeTrafficLightSpeedCap() const noexcept {
    return computeSignalSpeedCapFor(vehicleState_);
}

double SimulationEngine::computeSignalSpeedCapFor(const vehicle::VehicleState& state) const noexcept {
    double cap = std::numeric_limits<double>::infinity();
    const double cosH = std::cos(state.heading);
    const double sinH = std::sin(state.heading);

    for (const auto& light : roadGraph_.trafficLights()) {
        const auto& lcfg = light.config();
        const double headingDiff = std::abs(
            physics::KinematicBicycleModel::normalizeAngle(state.heading - lcfg.approachHeading)
        );
        if (headingDiff > 0.75) {
            continue;
        }

        const double dx = lcfg.stopLinePosition.x - state.x;
        const double dy = lcfg.stopLinePosition.y - state.y;
        const double localX =  dx * cosH + dy * sinH;
        const double localY = -dx * sinH + dy * cosH;

        if (localX >= -0.5 && localX <= 26.0 && std::abs(localY) <= 3.5) {
            const world::SignalPhase phase = light.phase();
            const bool mustStop = (phase == world::SignalPhase::Red) ||
                                  (phase == world::SignalPhase::Yellow && localX > 4.0);
            if (mustStop) {
                const double stopBuffer = 0.5 * config_.vehicleLength + 0.6;
                const double distToStop = std::max(0.0, localX - stopBuffer);
                if (distToStop <= 0.4) {
                    return 0.0;
                }
                const double comfortableDecel = 0.35 * config_.maxDeceleration;
                cap = std::min(cap, std::sqrt(2.0 * comfortableDecel * distToStop));
            }
        }
    }
    return cap;
}

std::vector<world::Vec2> SimulationEngine::buildPredictedCurve(
    const vehicle::VehicleState& state,
    const std::vector<world::Vec2>& routeWaypoints,
    double cruiseSpeed) const {
    std::vector<world::Vec2> curve;
    if (routeWaypoints.size() < 2) {
        return curve;
    }

    curve.push_back(world::Vec2{state.x, state.y});

    const double distToEnd = std::hypot(routeWaypoints.back().x - state.x, routeWaypoints.back().y - state.y);
    if (distToEnd <= config_.goalTolerance) {
        return curve;
    }

    control::PurePursuitController simPp(makePurePursuitConfig(config_));
    vehicle::VehicleState simState = state;
    simState.speed = std::max(std::abs(state.speed), std::min(cruiseSpeed, 4.0));

    constexpr double simDt = 0.125;
    constexpr int maxSteps = 20; // 2.5 s look-ahead curved ribbon

    for (int k = 0; k < maxSteps; ++k) {
        const double rem = std::hypot(routeWaypoints.back().x - simState.x, routeWaypoints.back().y - simState.y);
        if (rem <= config_.goalTolerance) {
            curve.push_back(routeWaypoints.back());
            break;
        }
        const auto ppOut = simPp.compute(simState, routeWaypoints);
        const vehicle::ControlCommand cmd{.throttle = 0.0, .brake = 0.0, .targetSteeringAngle = ppOut.steeringAngle};
        simState = bicycleModel_.step(simState, cmd, simDt);
        simState.speed = std::max(simState.speed, 3.5);
        curve.push_back(world::Vec2{simState.x, simState.y});
    }
    return curve;
}

void SimulationEngine::updateV2VCoordination(double dt) {
    std::vector<coordination::V2VAgentInput> agents;
    agents.reserve(1 + secondaryEgos_.size() + trafficVehicles_.size());

    agents.push_back(coordination::V2VAgentInput{
        .vehicleId = primaryEgoLabel_,
        .isEgo = true,
        .egoIndex = 0,
        .trafficId = 0,
        .state = vehicleState_,
        .path = activeRoute_.waypoints,
        .basePriority = 2,
        .isChangingPath = (plannerStatus_ == PlannerStatus::AvoidingObstacle),
        .isForcedStop = (plannerStatus_ == PlannerStatus::SafeStop ||
                         plannerStatus_ == PlannerStatus::EmergencyBrake ||
                         holdingAtRedLight_)
    });

    for (std::size_t i = 0; i < secondaryEgos_.size(); ++i) {
        const auto& sec = secondaryEgos_[i];
        agents.push_back(coordination::V2VAgentInput{
            .vehicleId = sec.label,
            .isEgo = true,
            .egoIndex = i + 1,
            .trafficId = 0,
            .state = sec.state,
            .path = sec.waypoints,
            .basePriority = 2,
            .isChangingPath = (sec.plannerStatus == PlannerStatus::AvoidingObstacle),
            .isForcedStop = (sec.plannerStatus == PlannerStatus::SafeStop ||
                             sec.plannerStatus == PlannerStatus::EmergencyBrake)
        });
    }

    for (const auto& tv : trafficVehicles_) {
        const std::string tvId = tv.config().label.empty()
            ? ("Traffic-" + std::to_string(tv.id()))
            : tv.config().label;
        agents.push_back(coordination::V2VAgentInput{
            .vehicleId = tvId,
            .isEgo = false,
            .egoIndex = 0,
            .trafficId = tv.id(),
            .state = tv.state(),
            .path = tv.routeWaypoints(),
            .basePriority = 1,
            .isChangingPath = false,
            .isForcedStop = (tv.behaviorState() == traffic::TrafficBehaviorState::StopAtRedLight)
        });
    }

    v2vMessages_ = v2vCoordinator_.evaluate(agents, dt);

    // Sync secondary ego signals and emit logs on meaningful coordination transitions
    for (const auto& msg : v2vMessages_) {
        if (msg.isEgo && msg.egoIndex > 0 && (msg.egoIndex - 1) < secondaryEgos_.size()) {
            secondaryEgos_[msg.egoIndex - 1].v2vSignal = msg.signal;
            secondaryEgos_[msg.egoIndex - 1].yieldToId = msg.yieldToId;
        }

        const auto it = prevV2VSignals_.find(msg.vehicleId);
        const bool changed = (it == prevV2VSignals_.end() || it->second != msg.signal);
        if (changed && msg.isEgo) {
            if (msg.signal == coordination::V2VSignal::Yielding && !msg.reason.empty()) {
                metrics_.logEvent(simulationTime_, analytics::EventSeverity::Warning,
                                  "V2VCoordinator", msg.reason);
            } else if (msg.signal == coordination::V2VSignal::ChangingPath) {
                metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                                  "V2VCoordinator", msg.vehicleId + " broadcasting ChangingPath (DWA avoidance).");
            }
        }
        prevV2VSignals_[msg.vehicleId] = msg.signal;
    }
}

bool SimulationEngine::replanContinuousRoute(const vehicle::VehicleState& state,
                                             std::mt19937& rng,
                                             std::vector<world::Vec2>& outWaypoints,
                                             std::string& outGoalName) const {
    const auto& nodes = roadGraph_.nodes();
    if (nodes.size() < 2) {
        return false;
    }

    // Find closest node with outbound edges
    world::NodeId startNode = 0;
    double bestDistSq = std::numeric_limits<double>::infinity();
    for (const auto& n : nodes) {
        if (roadGraph_.edgesFrom(n.id).empty()) {
            continue;
        }
        const double dx = n.position.x - state.x;
        const double dy = n.position.y - state.y;
        const double dSq = dx * dx + dy * dy;
        if (dSq < bestDistSq) {
            bestDistSq = dSq;
            startNode = n.id;
        }
    }

    // Collect reachable candidates (prefer nodes >= 40 m away so vehicle drives through intersections)
    std::vector<world::NodeId> candidates;
    for (const auto& n : nodes) {
        if (n.id == startNode || roadGraph_.edgesFrom(n.id).empty()) {
            continue;
        }
        const double d = std::hypot(n.position.x - nodes[startNode].position.x,
                                    n.position.y - nodes[startNode].position.y);
        if (d >= 40.0) {
            const auto check = planner_.plan(roadGraph_, startNode, n.id);
            if (check.found && check.waypoints.size() >= 2) {
                candidates.push_back(n.id);
            }
        }
    }
    if (candidates.empty()) {
        return false;
    }

    std::uniform_int_distribution<std::size_t> dist(0, candidates.size() - 1);
    const world::NodeId goalNode = candidates[dist(rng)];
    const auto route = planner_.plan(roadGraph_, startNode, goalNode);
    if (!route.found || route.waypoints.size() < 2) {
        return false;
    }

    outGoalName = roadGraph_.node(goalNode).name;
    outWaypoints.clear();
    outWaypoints.push_back(world::Vec2{state.x, state.y});

    // Apply right-hand lane offset (2.15 m) to keep opposing traffic separated
    constexpr double kLaneOffset = 2.15;
    for (std::size_t i = 0; i < route.waypoints.size(); ++i) {
        const std::size_t aIdx = (i + 1 < route.waypoints.size()) ? i : (i - 1);
        const std::size_t bIdx = (i + 1 < route.waypoints.size()) ? (i + 1) : i;
        const double dx = route.waypoints[bIdx].x - route.waypoints[aIdx].x;
        const double dy = route.waypoints[bIdx].y - route.waypoints[aIdx].y;
        const double len = std::hypot(dx, dy);
        if (len > 1e-6) {
            const double rx =  dy / len;
            const double ry = -dx / len;
            outWaypoints.push_back(world::Vec2{
                route.waypoints[i].x + kLaneOffset * rx,
                route.waypoints[i].y + kLaneOffset * ry
            });
        } else {
            outWaypoints.push_back(route.waypoints[i]);
        }
    }
    return outWaypoints.size() >= 2;
}

void SimulationEngine::updateSecondaryEgos(double dt) {
    for (auto& sec : secondaryEgos_) {
        if (sec.waypoints.size() < 2 || sec.destinationReached) {
            if (config_.continuousLoop && sec.destinationReached) {
                std::vector<world::Vec2> nextWps;
                std::string nextGoal;
                if (replanContinuousRoute(sec.state, sec.rng, nextWps, nextGoal)) {
                    sec.waypoints = std::move(nextWps);
                    sec.purePursuit.reset();
                    sec.speedPid.reset();
                    sec.destinationReached = false;
                    sec.plannerStatus = PlannerStatus::FollowingPath;
                    metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                                      "Navigation", sec.label + " replanned continuous A* route to " + nextGoal + ".");
                }
            }
            if (sec.destinationReached || sec.waypoints.size() < 2) {
                sec.state = bicycleModel_.step(
                    sec.state,
                    vehicle::ControlCommand{.throttle = 0.0, .brake = 1.0, .targetSteeringAngle = 0.0},
                    dt
                );
                continue;
            }
        }

        const double distGoal = std::hypot(sec.waypoints.back().x - sec.state.x,
                                           sec.waypoints.back().y - sec.state.y);
        const std::size_t secNWps = sec.waypoints.size();
        const bool secClosedLoop =
            (secNWps >= 4) &&
            (std::hypot(sec.waypoints.front().x - sec.waypoints.back().x,
                        sec.waypoints.front().y - sec.waypoints.back().y) < 6.0);
        const bool secNearEnd =
            (secNWps < 4) || (sec.purePursuit.closestSegmentIndex() + 2 >= secNWps - 1);

        if (secNearEnd && distGoal <= std::max(config_.goalTolerance, 2.6)) {
            if (config_.continuousLoop) {
                if (secClosedLoop) {
                    sec.purePursuit.reset();
                    sec.plannerStatus = PlannerStatus::FollowingPath;
                    metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                                      "Navigation", sec.label + " completed lap — wrapping seamlessly to waypoint 0.");
                } else {
                    std::vector<world::Vec2> nextWps;
                    std::string nextGoal;
                    if (replanContinuousRoute(sec.state, sec.rng, nextWps, nextGoal)) {
                        sec.waypoints = std::move(nextWps);
                        sec.purePursuit.reset();
                        sec.speedPid.reset();
                        sec.plannerStatus = PlannerStatus::FollowingPath;
                        metrics_.logEvent(simulationTime_, analytics::EventSeverity::Info,
                                          "Navigation", sec.label + " reached goal — replanned A* route to " + nextGoal + ".");
                    }
                }
            } else if (!secClosedLoop) {
                const double stopErr = 0.0 - sec.state.speed;
                const double accel = sec.speedPid.update(stopErr, dt);
                const double brake = std::clamp(std::max(0.5, -accel / config_.maxDeceleration), 0.0, 1.0);
                sec.state = bicycleModel_.step(
                    sec.state,
                    vehicle::ControlCommand{.throttle = 0.0, .brake = brake, .targetSteeringAngle = 0.0},
                    dt
                );
                if (std::abs(sec.state.speed) <= config_.stopSpeedTolerance) {
                    sec.state.speed = 0.0;
                    sec.destinationReached = true;
                    sec.plannerStatus = PlannerStatus::DestinationReached;
                }
                continue;
            }
        }

        const auto ppOut = sec.purePursuit.compute(sec.state, sec.waypoints);
        const double steerRatio = std::clamp(std::abs(ppOut.steeringAngle) / config_.maxSteeringAngle, 0.0, 1.0);
        const double turnCap = std::max(3.2, sec.cruiseSpeed * (1.0 - 0.55 * steerRatio));
        const double approachCap = (config_.continuousLoop || secClosedLoop)
            ? sec.cruiseSpeed
            : std::sqrt(2.0 * 0.35 * config_.maxDeceleration *
                        std::max(0.0, distGoal - 0.4 * config_.goalTolerance));
        const double sigCap = computeSignalSpeedCapFor(sec.state);

        // Car-following forward gap check for secondary ego vehicle
        double minForwardGap = std::numeric_limits<double>::infinity();
        const double cosH = std::cos(sec.state.heading);
        const double sinH = std::sin(sec.state.heading);
        const auto inspectAhead = [&](const world::Vec2& pos, double otherLen, double otherWid) {
            const double dx = pos.x - sec.state.x;
            const double dy = pos.y - sec.state.y;
            const double localX =  dx * cosH + dy * sinH;
            const double localY = -dx * sinH + dy * cosH;
            const double corridor = 0.5 * (config_.vehicleWidth + otherWid) + 0.55;
            if (localX > 0.0 && localX < 26.0 && std::abs(localY) <= corridor) {
                minForwardGap = std::min(minForwardGap, localX - 0.5 * (config_.vehicleLength + otherLen));
            }
        };
        inspectAhead(world::Vec2{vehicleState_.x, vehicleState_.y}, config_.vehicleLength, config_.vehicleWidth);
        for (const auto& tv : trafficVehicles_) {
            inspectAhead(world::Vec2{tv.state().x, tv.state().y}, tv.config().length, tv.config().width);
        }
        for (const auto& obs : roadGraph_.staticObstacles()) {
            inspectAhead(obs.position, obs.length, obs.width);
        }

        double followCap = sec.cruiseSpeed;
        const double requiredGap = 4.2 + 1.25 * std::max(0.0, sec.state.speed);
        if (minForwardGap < requiredGap + 6.5) {
            if (minForwardGap <= 3.0) {
                followCap = 0.0;
            } else {
                const double scale = std::clamp(
                    (minForwardGap - 3.0) / std::max(1.0, requiredGap + 6.5 - 3.0),
                    0.0, 1.0
                );
                followCap = std::min(followCap, sec.cruiseSpeed * scale);
            }
        }

        double v2vCap = sec.cruiseSpeed;
        if (sec.v2vSignal == coordination::V2VSignal::Yielding) {
            const double distCenter = std::hypot(sec.state.x, sec.state.y);
            const double proj = ((-sec.state.x * cosH) + (-sec.state.y * sinH)) / std::max(distCenter, 1e-6);
            if (proj > 0.30 && distCenter >= 6.5 && distCenter <= 13.5) {
                bool partnerClose = true;
                if (!sec.yieldToId.empty()) {
                    if (const auto partnerMsg = v2vMessageFor(sec.yieldToId)) {
                        const double pDist = std::hypot(partnerMsg->position.x, partnerMsg->position.y);
                        partnerClose = (pDist <= 17.5 || partnerMsg->etaToIntersectionSeconds <= 1.6);
                    }
                }
                if (partnerClose) {
                    v2vCap = (distCenter <= 10.5) ? 0.0 : 2.6;
                }
            }
        }

        const double targetSpeed = std::min({sec.cruiseSpeed, turnCap, approachCap, sigCap, followCap, v2vCap});

        vehicle::ControlCommand cmd{};
        cmd.targetSteeringAngle = ppOut.steeringAngle;
        if ((sigCap <= 0.05 || v2vCap <= 0.05 || followCap <= 0.05) && sec.state.speed <= 0.45) {
            cmd.brake = 1.0;
            sec.speedPid.reset();
        } else {
            const double accelCmd = sec.speedPid.update(targetSpeed - sec.state.speed, dt);
            cmd.throttle = accelCmd >= 0.0 ? std::clamp(accelCmd / config_.maxAcceleration, 0.0, 1.0) : 0.0;
            cmd.brake = accelCmd < 0.0 ? std::clamp(-accelCmd / config_.maxDeceleration, 0.0, 1.0) : 0.0;
        }

        const vehicle::VehicleState candSec = bicycleModel_.step(sec.state, cmd, dt);
        const safety::OrientedBox candBox = safety::OrientedBox::fromVehicleState(
            candSec, config_.vehicleLength, config_.vehicleWidth
        );
        bool secBlocked = safety::CollisionDetector::intersects(
            candBox, safety::OrientedBox::fromVehicleState(vehicleState_, config_.vehicleLength, config_.vehicleWidth)
        );
        if (!secBlocked) {
            for (const auto& tv : trafficVehicles_) {
                if (safety::CollisionDetector::intersects(
                        candBox, safety::OrientedBox::fromVehicleState(tv.state(), tv.config().length, tv.config().width))) {
                    secBlocked = true;
                    break;
                }
            }
        }
        if (secBlocked) {
            sec.state.speed = 0.0;
            sec.state.acceleration = 0.0;
        } else {
            sec.state = candSec;
        }
        sec.plannerStatus = PlannerStatus::FollowingPath;
    }
}

void SimulationEngine::updateTrailAndLinks() {
    const auto appendTrail = [](std::vector<world::Vec2>& trail, const vehicle::VehicleState& s) {
        if (trail.empty()) {
            trail.push_back(world::Vec2{s.x, s.y});
            return;
        }
        const double d = std::hypot(s.x - trail.back().x, s.y - trail.back().y);
        if (d >= 0.75) {
            trail.push_back(world::Vec2{s.x, s.y});
            if (trail.size() > 80) {
                trail.erase(trail.begin());
            }
        }
    };

    appendTrail(primaryTrailHistory_, vehicleState_);
    if (activeRoute_.found && targetStatus_ == TargetStatus::Driving) {
        primaryPredictedCurve_ = buildPredictedCurve(vehicleState_, activeRoute_.waypoints, config_.cruiseSpeed);
    } else {
        primaryPredictedCurve_.clear();
    }

    for (auto& sec : secondaryEgos_) {
        appendTrail(sec.trailHistory, sec.state);
        if (!sec.destinationReached && sec.waypoints.size() >= 2) {
            sec.predictedCurve = buildPredictedCurve(sec.state, sec.waypoints, sec.cruiseSpeed);
        } else {
            sec.predictedCurve.clear();
        }
    }

    // Recompute real perception monitoring links from VirtualSensor detections
    monitoringLinks_.clear();
    const auto trafficStates = collectTrafficStates();

    const auto collectLinksForEgo = [&](std::size_t egoIdx,
                                        const std::string& egoLbl,
                                        const vehicle::VehicleState& egoState,
                                        const perception::SensorScan& scan) {
        for (const auto& obs : scan.detectedObstacles) {
            if (!obs.isVehicle || obs.obstacleId < 1'000'000ULL) {
                continue;
            }
            const std::size_t tvIdx = static_cast<std::size_t>(obs.obstacleId - 1'000'000ULL);
            if (tvIdx >= trafficVehicles_.size()) {
                continue;
            }
            const auto& tv = trafficVehicles_[tvIdx];
            monitoringLinks_.push_back(MonitoringLink{
                .egoIndex = egoIdx,
                .egoLabel = egoLbl,
                .targetTrafficId = tv.id(),
                .targetLabel = tv.config().label.empty() ? ("Traffic-" + std::to_string(tv.id())) : tv.config().label,
                .egoPosition = world::Vec2{egoState.x, egoState.y},
                .targetPosition = world::Vec2{tv.state().x, tv.state().y},
                .distance = obs.distance
            });
        }
    };

    collectLinksForEgo(0, primaryEgoLabel_, vehicleState_, lastSensorScan_);

    for (std::size_t i = 0; i < secondaryEgos_.size(); ++i) {
        const auto& sec = secondaryEgos_[i];
        const auto secScan = virtualSensor_.scan(
            sec.state,
            roadGraph_.staticObstacles(),
            trafficStates,
            4.4,
            1.9
        );
        collectLinksForEgo(i + 1, sec.label, sec.state, secScan);
    }
}

world::Vec2 SimulationEngine::computeLocalGoalAlongRoute(double horizonMeters) const noexcept {
    const auto& pts = activeRoute_.waypoints;
    if (pts.empty()) {
        return world::Vec2{vehicleState_.x, vehicleState_.y};
    }
    if (pts.size() == 1) {
        return pts.front();
    }

    std::size_t bestSeg = 0;
    double bestT = 0.0;
    double bestDistSq = std::numeric_limits<double>::infinity();

    for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        const double abx = pts[i + 1].x - pts[i].x;
        const double aby = pts[i + 1].y - pts[i].y;
        const double abLenSq = abx * abx + aby * aby;
        double t = 0.0;
        if (abLenSq > 1e-12) {
            t = std::clamp(
                ((vehicleState_.x - pts[i].x) * abx + (vehicleState_.y - pts[i].y) * aby) / abLenSq,
                0.0,
                1.0
            );
        }
        const double px = pts[i].x + t * abx;
        const double py = pts[i].y + t * aby;
        const double dx = vehicleState_.x - px;
        const double dy = vehicleState_.y - py;
        const double dSq = dx * dx + dy * dy;
        if (dSq < bestDistSq) {
            bestDistSq = dSq;
            bestSeg = i;
            bestT = t;
        }
    }

    double remaining = horizonMeters;
    world::Vec2 cursor{
        pts[bestSeg].x + bestT * (pts[bestSeg + 1].x - pts[bestSeg].x),
        pts[bestSeg].y + bestT * (pts[bestSeg + 1].y - pts[bestSeg].y)
    };

    for (std::size_t i = bestSeg; i + 1 < pts.size(); ++i) {
        const double segDx = pts[i + 1].x - cursor.x;
        const double segDy = pts[i + 1].y - cursor.y;
        const double segLen = std::hypot(segDx, segDy);
        if (segLen >= remaining && segLen > 1e-9) {
            const double frac = remaining / segLen;
            return world::Vec2{cursor.x + frac * segDx, cursor.y + frac * segDy};
        }
        remaining -= segLen;
        cursor = pts[i + 1];
    }

    return pts.back();
}

void SimulationEngine::updateAutonomousControl(double dt) {
    if (!activeRoute_.found || activeRoute_.waypoints.empty()) {
        targetStatus_ = TargetStatus::NoRoute;
        plannerStatus_ = PlannerStatus::NoRoute;
        localTrajectory_.clear();
        lookAheadPoint_.reset();
        controlCommand_ = vehicle::ControlCommand{.throttle = 0.0, .brake = 1.0, .targetSteeringAngle = 0.0};
        return;
    }

    if (targetStatus_ == TargetStatus::DestinationReached) {
        plannerStatus_ = PlannerStatus::DestinationReached;
        localTrajectory_.clear();
        lookAheadPoint_.reset();
        controlCommand_ = vehicle::ControlCommand{.throttle = 0.0, .brake = 1.0, .targetSteeringAngle = 0.0};
        return;
    }

    const double distToGoal = distanceToGoal();
    const bool isClosedLoop =
        (activeRoute_.waypoints.size() >= 4) &&
        (std::hypot(activeRoute_.waypoints.front().x - activeRoute_.waypoints.back().x,
                    activeRoute_.waypoints.front().y - activeRoute_.waypoints.back().y) < 6.0);
    if (!config_.continuousLoop && !isClosedLoop && distToGoal <= config_.goalTolerance) {
        plannerStatus_ = PlannerStatus::FollowingPath;
        localTrajectory_.clear();
        lookAheadPoint_ = activeRoute_.waypoints.back();
        const double stopError = 0.0 - vehicleState_.speed;
        const double accelCmd = speedPid_.update(stopError, dt);
        const double brakeEffort = std::clamp(
            std::max(0.4, -accelCmd / config_.maxDeceleration),
            0.0,
            1.0
        );
        controlCommand_ = vehicle::ControlCommand{
            .throttle = 0.0,
            .brake = brakeEffort,
            .targetSteeringAngle = 0.0
        };
        return;
    }

    const control::PurePursuitOutput ppOut = purePursuit_.compute(vehicleState_, activeRoute_.waypoints);
    if (ppOut.hasTarget) {
        lookAheadPoint_ = ppOut.lookAheadPoint;
    } else {
        lookAheadPoint_.reset();
    }

    const double baseCruise = std::min(config_.cruiseSpeed, config_.maxSpeed);
    const double comfortableDecel = 0.35 * config_.maxDeceleration;
    const double stoppingMargin = std::max(0.0, distToGoal - 0.4 * config_.goalTolerance);
    const double approachSpeedCap = (config_.continuousLoop || isClosedLoop)
        ? baseCruise
        : std::sqrt(2.0 * comfortableDecel * stoppingMargin);
    const double signalSpeedCap = computeTrafficLightSpeedCap();

    // Forward longitudinal car-following speed cap against vehicles ahead in lane
    const double cosH = std::cos(vehicleState_.heading);
    const double sinH = std::sin(vehicleState_.heading);
    double minForwardVehicleGap = std::numeric_limits<double>::infinity();
    const auto inspectLeadVehicle = [&](const vehicle::VehicleState& otherState, double otherLen, double otherWid) {
        const double dx = otherState.x - vehicleState_.x;
        const double dy = otherState.y - vehicleState_.y;
        const double localX =  dx * cosH + dy * sinH;
        const double localY = -dx * sinH + dy * cosH;
        const double hdgDiff = std::abs(physics::KinematicBicycleModel::normalizeAngle(otherState.heading - vehicleState_.heading));
        const double corridor = 0.5 * (config_.vehicleWidth + otherWid) + 0.50;
        if (localX > 0.0 && localX < 24.0 && std::abs(localY) <= corridor && hdgDiff < 1.1) {
            minForwardVehicleGap = std::min(minForwardVehicleGap, localX - 0.5 * (config_.vehicleLength + otherLen));
        }
    };
    for (const auto& sec : secondaryEgos_) {
        inspectLeadVehicle(sec.state, config_.vehicleLength, config_.vehicleWidth);
    }
    for (const auto& tv : trafficVehicles_) {
        inspectLeadVehicle(tv.state(), tv.config().length, tv.config().width);
    }
    double followSpeedCap = baseCruise;
    const double requiredGap = 4.2 + 1.25 * std::max(0.0, vehicleState_.speed);
    if (minForwardVehicleGap < requiredGap + 6.5) {
        if (minForwardVehicleGap <= 3.0) {
            followSpeedCap = 0.0;
        } else {
            const double scale = std::clamp(
                (minForwardVehicleGap - 3.0) / std::max(1.0, requiredGap + 6.5 - 3.0),
                0.0, 1.0
            );
            followSpeedCap = std::min(followSpeedCap, baseCruise * scale);
        }
    }

    double v2vYieldCap = baseCruise;
    if (const auto myV2V = v2vMessageFor(primaryEgoLabel_)) {
        if (myV2V->signal == coordination::V2VSignal::Yielding) {
            const double distCenter = std::hypot(vehicleState_.x, vehicleState_.y);
            const double proj = ((-vehicleState_.x * cosH) + (-vehicleState_.y * sinH)) / std::max(distCenter, 1e-6);
            if (proj > 0.30 && distCenter >= 6.5 && distCenter <= 13.5) {
                bool partnerClose = true;
                if (!myV2V->yieldToId.empty()) {
                    if (const auto partnerMsg = v2vMessageFor(myV2V->yieldToId)) {
                        const double pDist = std::hypot(partnerMsg->position.x, partnerMsg->position.y);
                        partnerClose = (pDist <= 17.5 || partnerMsg->etaToIntersectionSeconds <= 1.6);
                    }
                }
                if (partnerClose) {
                    v2vYieldCap = (distCenter <= 10.5) ? 0.0 : 2.6;
                }
            }
        }
    }

    if (signalSpeedCap <= 0.05 || v2vYieldCap <= 0.05 || followSpeedCap <= 0.05) {
        if (signalSpeedCap <= 0.05) {
            holdingAtRedLight_ = true;
        }
        plannerStatus_ = PlannerStatus::FollowingPath;
        localTrajectory_.clear();
        speedPid_.reset();
        controlCommand_ = vehicle::ControlCommand{
            .throttle = 0.0,
            .brake = 1.0,
            .targetSteeringAngle = ppOut.steeringAngle
        };
        return;
    }

    const auto pointDistToActivePath = [&](const world::Vec2& p) -> double {
        const auto& pts = activeRoute_.waypoints;
        if (pts.size() < 2) {
            return std::numeric_limits<double>::infinity();
        }
        double bestSq = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
            const double abx = pts[i + 1].x - pts[i].x;
            const double aby = pts[i + 1].y - pts[i].y;
            const double abLenSq = abx * abx + aby * aby;
            double t = 0.0;
            if (abLenSq > 1e-12) {
                t = std::clamp(((p.x - pts[i].x) * abx + (p.y - pts[i].y) * aby) / abLenSq, 0.0, 1.0);
            }
            const double cx = pts[i].x + t * abx;
            const double cy = pts[i].y + t * aby;
            bestSq = std::min(bestSq, (p.x - cx) * (p.x - cx) + (p.y - cy) * (p.y - cy));
        }
        return std::sqrt(bestSq);
    };

    bool obstacleInRange = false;
    for (const auto& obs : lastSensorScan_.detectedObstacles) {
        if (!obs.isVehicle) {
            if (obs.distance <= config_.dwaActivationDistance) {
                obstacleInRange = true;
                break;
            }
        } else if (obs.distance <= 13.0 && obs.obstacleId >= 1'000'000ULL) {
            const std::size_t tvIdx = static_cast<std::size_t>(obs.obstacleId - 1'000'000ULL);
            const bool isStalledTraffic =
                (tvIdx < trafficVehicles_.size()) &&
                (trafficVehicles_[tvIdx].state().speed < 0.35) &&
                (trafficVehicles_[tvIdx].behaviorState() != traffic::TrafficBehaviorState::StopAtRedLight);
            if (isStalledTraffic) {
                const double localX = (obs.center.x - vehicleState_.x) * cosH +
                                      (obs.center.y - vehicleState_.y) * sinH;
                if (localX > 1.5 && pointDistToActivePath(obs.center) <= 1.5) {
                    obstacleInRange = true;
                    break;
                }
            }
        }
    }

    if (obstacleInRange) {
        const world::Vec2 localGoal = computeLocalGoalAlongRoute(18.0);
        const double desiredDwaSpeed = std::min({baseCruise * 0.85, approachSpeedCap, signalSpeedCap});
        const planning::DWAResult dwaOut = dwaPlanner_.plan(
            vehicleState_,
            localGoal,
            desiredDwaSpeed,
            bicycleModel_.parameters(),
            lastSensorScan_.detectedObstacles,
            activeRoute_.waypoints
        );

        if (dwaOut.status == planning::DWAResult::Status::SafeStop) {
            plannerStatus_ = PlannerStatus::SafeStop;
            localTrajectory_.clear();
            controlCommand_ = vehicle::ControlCommand{
                .throttle = 0.0,
                .brake = 1.0,
                .targetSteeringAngle = 0.0
            };
            return;
        }

        plannerStatus_ = PlannerStatus::AvoidingObstacle;
        localTrajectory_ = dwaOut.bestTrajectory;

        const double clampedDwaTarget = std::min(dwaOut.targetSpeed, signalSpeedCap);
        const double accelCmd = speedPid_.update(clampedDwaTarget - vehicleState_.speed, dt);
        const double throttle = accelCmd >= 0.0
            ? std::clamp(accelCmd / config_.maxAcceleration, 0.0, 1.0)
            : 0.0;
        const double brake = accelCmd < 0.0
            ? std::clamp(-accelCmd / config_.maxDeceleration, 0.0, 1.0)
            : 0.0;

        controlCommand_ = vehicle::ControlCommand{
            .throttle = throttle,
            .brake = brake,
            .targetSteeringAngle = dwaOut.targetSteeringAngle
        };
        return;
    }

    plannerStatus_ = PlannerStatus::FollowingPath;
    localTrajectory_.clear();

    const double steerRatio = std::clamp(
        std::abs(ppOut.steeringAngle) / config_.maxSteeringAngle,
        0.0,
        1.0
    );
    const double turnSpeedCap = std::max(3.2, baseCruise * (1.0 - 0.60 * steerRatio));
    const double targetSpeed = std::min({baseCruise, turnSpeedCap, approachSpeedCap, signalSpeedCap, followSpeedCap, v2vYieldCap});

    const double accelCmd = speedPid_.update(targetSpeed - vehicleState_.speed, dt);
    const double throttle = accelCmd >= 0.0
        ? std::clamp(accelCmd / config_.maxAcceleration, 0.0, 1.0)
        : 0.0;
    const double brake = accelCmd < 0.0
        ? std::clamp(-accelCmd / config_.maxDeceleration, 0.0, 1.0)
        : 0.0;

    controlCommand_ = vehicle::ControlCommand{
        .throttle = throttle,
        .brake = brake,
        .targetSteeringAngle = ppOut.steeringAngle
    };
}

} // namespace autosimx::core
