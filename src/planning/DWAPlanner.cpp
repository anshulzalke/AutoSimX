#include "autosimx/planning/DWAPlanner.hpp"
#include "autosimx/safety/CollisionDetector.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace autosimx::planning {

namespace {

struct EvaluatedCandidate {
    double targetSpeed{0.0};
    double targetSteer{0.0};
    double progressScore{0.0};
    double headingScore{0.0};
    double clearanceScore{0.0};
    double velocityScore{0.0};
    double smoothnessPenalty{0.0};
    double minClearance{0.0};
    std::vector<world::Vec2> trajectory{};
};

double distanceToPolyline(const world::Vec2& p, const std::vector<world::Vec2>& path) noexcept {
    if (path.empty()) {
        return 0.0;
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
        const double cx = a.x + t * abx;
        const double cy = a.y + t * aby;
        const double dx = p.x - cx;
        const double dy = p.y - cy;
        bestSq = std::min(bestSq, dx * dx + dy * dy);
    }
    return std::sqrt(bestSq);
}

} // namespace

DWAPlanner::DWAPlanner(DWAConfig config)
    : config_(config) {
    if (!config_.isValid()) {
        throw std::invalid_argument("DWAConfig contains invalid parameters.");
    }
}

DWAResult DWAPlanner::plan(const vehicle::VehicleState& state,
                           const world::Vec2& localGoal,
                           double desiredSpeed,
                           const physics::BicycleParameters& vehicleParams,
                           const std::vector<perception::DetectedObstacle>& obstacles,
                           const std::vector<world::Vec2>& referencePath) const {
    DWAResult result{};
    const physics::KinematicBicycleModel model(vehicleParams);

    std::vector<safety::OrientedBox> obstacleBoxes;
    obstacleBoxes.reserve(obstacles.size());
    for (const auto& obs : obstacles) {
        obstacleBoxes.push_back(safety::OrientedBox::fromDetectedObstacle(obs));
    }

    const double clampedDesiredSpeed = std::clamp(desiredSpeed, 0.5, vehicleParams.maxSpeed);
    const double maxReachableV = std::min(
        clampedDesiredSpeed,
        std::max(1.5, state.speed + vehicleParams.maxAcceleration * config_.controlWindowDt)
    );
    const double minReachableV = std::clamp(
        state.speed - vehicleParams.maxDeceleration * config_.controlWindowDt,
        0.8,
        maxReachableV
    );

    const double maxSteerDelta = vehicleParams.maxSteeringRate * config_.controlWindowDt;
    const double minSteer = std::max(-vehicleParams.maxSteeringAngle, state.steeringAngle - maxSteerDelta);
    const double maxSteer = std::min( vehicleParams.maxSteeringAngle, state.steeringAngle + maxSteerDelta);

    const int rolloutSteps = std::max(
        1,
        static_cast<int>(std::ceil(config_.predictionHorizon / config_.simulationStep))
    );
    const double simDt = config_.simulationStep;
    const double startGoalDist = std::hypot(localGoal.x - state.x, localGoal.y - state.y);

    std::vector<EvaluatedCandidate> safePool;
    safePool.reserve(config_.velocitySamples * config_.steeringSamples);

    for (std::size_t vi = 0; vi < config_.velocitySamples; ++vi) {
        const double vFrac = (config_.velocitySamples > 1)
            ? static_cast<double>(vi) / static_cast<double>(config_.velocitySamples - 1)
            : 1.0;
        const double candV = minReachableV + vFrac * (maxReachableV - minReachableV);

        for (std::size_t si = 0; si < config_.steeringSamples; ++si) {
            const double sFrac = (config_.steeringSamples > 1)
                ? static_cast<double>(si) / static_cast<double>(config_.steeringSamples - 1)
                : 0.5;
            const double candSteer = minSteer + sFrac * (maxSteer - minSteer);

            ++result.evaluatedCandidates;

            vehicle::VehicleState simState = state;
            std::vector<world::Vec2> traj;
            traj.reserve(static_cast<std::size_t>(rolloutSteps) + 1);
            traj.push_back(world::Vec2{simState.x, simState.y});

            bool safe = true;
            double minClearance = config_.clearanceCap;

            for (int k = 0; k < rolloutSteps; ++k) {
                const double speedDiff = candV - simState.speed;
                const double reqAccel = speedDiff / simDt;
                vehicle::ControlCommand cmd{};
                if (reqAccel >= 0.0) {
                    cmd.throttle = std::clamp(reqAccel / vehicleParams.maxAcceleration, 0.0, 1.0);
                    cmd.brake = 0.0;
                } else {
                    cmd.throttle = 0.0;
                    cmd.brake = std::clamp(-reqAccel / vehicleParams.maxDeceleration, 0.0, 1.0);
                }
                cmd.targetSteeringAngle = candSteer;

                simState = model.step(simState, cmd, simDt);
                traj.push_back(world::Vec2{simState.x, simState.y});

                const safety::OrientedBox egoBox = safety::OrientedBox::fromVehicleState(
                    simState,
                    config_.vehicleLength,
                    config_.vehicleWidth
                );

                for (const auto& obsBox : obstacleBoxes) {
                    const double dist = safety::CollisionDetector::distanceBetween(egoBox, obsBox);
                    if (dist < config_.safetyMargin) {
                        safe = false;
                        break;
                    }
                    minClearance = std::min(minClearance, dist);
                }
                if (safe && referencePath.size() >= 2) {
                    const double lateralOffset = distanceToPolyline(
                        world::Vec2{simState.x, simState.y},
                        referencePath
                    );
                    if (lateralOffset > config_.maxCorridorDeviation) {
                        safe = false;
                    }
                }
                if (!safe) {
                    break;
                }
            }

            if (!safe) {
                continue;
            }

            const double endGoalDist = std::hypot(localGoal.x - simState.x, localGoal.y - simState.y);
            const double progress = startGoalDist - endGoalDist;

            const double angleToGoal = std::atan2(localGoal.y - simState.y, localGoal.x - simState.x);
            const double headingErr = std::abs(
                physics::KinematicBicycleModel::normalizeAngle(angleToGoal - simState.heading)
            );
            // When following a road corridor, reject trajectories that stall or turn away from the road
            if (referencePath.size() >= 2 && startGoalDist > 3.0 &&
                (progress <= 1.2 || headingErr > 1.20)) {
                continue;
            }
            const double headingAlign = 1.0 - (headingErr / std::numbers::pi);

            const double normClearance = std::clamp(minClearance / config_.clearanceCap, 0.0, 1.0);
            const double normVelocity = std::clamp(candV / clampedDesiredSpeed, 0.0, 1.0);

            const double speedJump = std::abs(candV - state.speed) / std::max(vehicleParams.maxSpeed, 1.0);
            const double steerJump = std::abs(candSteer - state.steeringAngle) /
                                     std::max(vehicleParams.maxSteeringAngle, 1e-3);

            safePool.push_back(EvaluatedCandidate{
                .targetSpeed = candV,
                .targetSteer = candSteer,
                .progressScore = progress,
                .headingScore = headingAlign,
                .clearanceScore = normClearance,
                .velocityScore = normVelocity,
                .smoothnessPenalty = 0.5 * (speedJump + steerJump),
                .minClearance = minClearance,
                .trajectory = std::move(traj)
            });
        }
    }

    result.safeCandidates = safePool.size();
    if (safePool.empty()) {
        result.status = DWAResult::Status::SafeStop;
        result.targetSpeed = 0.0;
        result.targetSteeringAngle = 0.0;
        result.minPredictedClearance = 0.0;
        return result;
    }

    // Normalize progress across safe candidates so weights are scale-consistent
    double minProg = safePool.front().progressScore;
    double maxProg = safePool.front().progressScore;
    for (const auto& c : safePool) {
        minProg = std::min(minProg, c.progressScore);
        maxProg = std::max(maxProg, c.progressScore);
    }
    const double progSpan = std::max(maxProg - minProg, 1e-6);

    double bestTotalScore = -std::numeric_limits<double>::infinity();
    const EvaluatedCandidate* best = &safePool.front();

    for (const auto& c : safePool) {
        const double normProg = (c.progressScore - minProg) / progSpan;
        const double total =
            config_.weightGoal       * normProg +
            config_.weightHeading    * c.headingScore +
            config_.weightClearance  * c.clearanceScore +
            config_.weightVelocity   * c.velocityScore -
            config_.weightSmoothness * c.smoothnessPenalty;

        if (total > bestTotalScore) {
            bestTotalScore = total;
            best = &c;
        }
    }

    result.status = DWAResult::Status::Ok;
    result.targetSpeed = best->targetSpeed;
    result.targetSteeringAngle = best->targetSteer;
    result.minPredictedClearance = best->minClearance;
    result.bestTrajectory = best->trajectory;
    return result;
}

const DWAConfig& DWAPlanner::config() const noexcept {
    return config_;
}

} // namespace autosimx::planning
