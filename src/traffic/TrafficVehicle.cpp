#include "autosimx/traffic/TrafficVehicle.hpp"
#include "autosimx/safety/CollisionDetector.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace autosimx::traffic {

bool TrafficVehicleConfig::isValid(const world::RoadGraph& graph) const noexcept {
    if ((routeNodes.size() < 2 && waypoints.size() < 2) ||
        desiredSpeed <= 0.0 ||
        length <= 0.0 ||
        width <= 0.0 ||
        wheelbase <= 0.0 ||
        safeTimeHeadway < 0.0 ||
        minFollowingGap <= 0.0) {
        return false;
    }
    for (world::NodeId nodeId : routeNodes) {
        if (!graph.hasNode(nodeId)) {
            return false;
        }
    }
    return true;
}

physics::BicycleParameters TrafficVehicle::makeBicycleParams(const TrafficVehicleConfig& cfg) noexcept {
    return physics::BicycleParameters{
        .wheelbase = cfg.wheelbase,
        .maxSpeed = std::max(cfg.desiredSpeed * 1.5, 15.0),
        .maxReverseSpeed = 3.0,
        .maxAcceleration = 3.5,
        .maxDeceleration = 8.0,
        .rollingDeceleration = 0.6,
        .maxSteeringAngle = 0.60,
        .maxSteeringRate = 2.0
    };
}

TrafficVehicle::TrafficVehicle(TrafficVehicleConfig config, const world::RoadGraph& graph)
    : config_(std::move(config)),
      model_(makeBicycleParams(config_)),
      purePursuit_(control::PurePursuitConfig{
          .wheelbase = config_.wheelbase,
          .minLookAhead = 3.8,
          .maxLookAhead = 12.0,
          .lookAheadGain = 0.6,
          .maxSteeringAngle = 0.60
      }),
      speedPid_(control::PIDConfig{
          .kp = 1.6,
          .ki = 0.2,
          .kd = 0.05,
          .minOutput = -8.0,
          .maxOutput = 3.5,
          .maxIntegral = 6.0
      }),
      rng_(config_.seed) {
    if (!config_.isValid(graph)) {
        throw std::invalid_argument("TrafficVehicleConfig contains invalid parameters or node IDs.");
    }
    reset(graph);
}

void TrafficVehicle::buildWaypoints(const world::RoadGraph& graph) {
    waypoints_.clear();
    if (config_.waypoints.size() >= 2) {
        waypoints_ = config_.waypoints;
        return;
    }

    std::vector<world::Vec2> centerPts;
    centerPts.reserve(config_.routeNodes.size() + 1);
    for (world::NodeId nodeId : config_.routeNodes) {
        centerPts.push_back(graph.node(nodeId).position);
    }
    if (config_.loopRoute && config_.routeNodes.size() >= 2 &&
        config_.routeNodes.front() != config_.routeNodes.back()) {
        centerPts.push_back(graph.node(config_.routeNodes.front()).position);
    }

    if (std::abs(config_.laneOffsetMeters) <= 1e-6 || centerPts.size() < 2) {
        waypoints_ = std::move(centerPts);
        return;
    }

    // Helper returning unit direction & right-hand normal for a segment
    const auto rightOffsetPoint = [&](const world::Vec2& p,
                                      const world::Vec2& from,
                                      const world::Vec2& to,
                                      double offset) -> world::Vec2 {
        const double dx = to.x - from.x;
        const double dy = to.y - from.y;
        const double len = std::hypot(dx, dy);
        if (len <= 1e-6) {
            return p;
        }
        return world::Vec2{p.x + offset * (dy / len), p.y - offset * (dx / len)};
    };

    const bool isClosedLoop =
        centerPts.size() >= 3 &&
        std::hypot(centerPts.front().x - centerPts.back().x,
                   centerPts.front().y - centerPts.back().y) < 1e-3;

    // Build corner-filleted right-hand lane waypoints
    for (std::size_t i = 0; i + 1 < centerPts.size(); ++i) {
        const world::Vec2& a = centerPts[i];
        const world::Vec2& b = centerPts[i + 1];
        const double segLen = std::hypot(b.x - a.x, b.y - a.y);
        if (segLen <= 1e-6) {
            continue;
        }
        const double ux = (b.x - a.x) / segLen;
        const double uy = (b.y - a.y) / segLen;

        if (i == 0) {
            waypoints_.push_back(rightOffsetPoint(a, a, b, config_.laneOffsetMeters));
        }

        // Check if corner at b turns into next segment
        const bool hasNext = (i + 2 < centerPts.size()) || isClosedLoop;
        if (hasNext) {
            const world::Vec2& c = (i + 2 < centerPts.size()) ? centerPts[i + 2] : centerPts[1];
            const double nextLen = std::hypot(c.x - b.x, c.y - b.y);
            if (nextLen > 1e-6) {
                const double vx = (c.x - b.x) / nextLen;
                const double vy = (c.y - b.y) / nextLen;
                const double dot = ux * vx + uy * vy;
                if (dot < 0.96) {
                    const double cutDist = std::min({6.8, segLen * 0.35, nextLen * 0.35});
                    const world::Vec2 pIn = rightOffsetPoint(
                        world::Vec2{b.x - ux * cutDist, b.y - uy * cutDist}, a, b, config_.laneOffsetMeters);
                    const world::Vec2 pOut = rightOffsetPoint(
                        world::Vec2{b.x + vx * cutDist, b.y + vy * cutDist}, b, c, config_.laneOffsetMeters);

                    waypoints_.push_back(pIn);
                    // Sample quadratic Bezier arc from pIn through corner miter toward pOut
                    const world::Vec2 cornerCtrl{
                        rightOffsetPoint(b, a, b, config_.laneOffsetMeters).x + 0.35 * (pOut.x - pIn.x) * 0.0,
                        rightOffsetPoint(b, a, b, config_.laneOffsetMeters).y
                    };
                    const world::Vec2 inOff = rightOffsetPoint(b, a, b, config_.laneOffsetMeters);
                    const world::Vec2 outOff = rightOffsetPoint(b, b, c, config_.laneOffsetMeters);
                    const world::Vec2 ctrl{0.5 * (inOff.x + outOff.x), 0.5 * (inOff.y + outOff.y)};
                    (void)cornerCtrl;
                    for (int k = 1; k <= 3; ++k) {
                        const double t = static_cast<double>(k) / 4.0;
                        const double mt = 1.0 - t;
                        waypoints_.push_back(world::Vec2{
                            mt * mt * pIn.x + 2.0 * mt * t * ctrl.x + t * t * pOut.x,
                            mt * mt * pIn.y + 2.0 * mt * t * ctrl.y + t * t * pOut.y
                        });
                    }
                    waypoints_.push_back(pOut);
                    continue;
                }
            }
        }
        waypoints_.push_back(rightOffsetPoint(b, a, b, config_.laneOffsetMeters));
    }

    if (isClosedLoop && waypoints_.size() >= 2) {
        waypoints_.push_back(waypoints_.front());
    }
}

void TrafficVehicle::reset(const world::RoadGraph& graph) {
    buildWaypoints(graph);
    purePursuit_.reset();
    speedPid_.reset();

    rng_.seed(config_.seed);
    std::uniform_real_distribution<double> speedDist(0.95, 1.04);
    std::uniform_real_distribution<double> delayDist(0.10, 0.30);
    speedJitterFactor_ = speedDist(rng_);
    greenReactionDelay_ = delayDist(rng_);

    greenWaitTimer_ = 0.0;
    stoppedAtLight_ = false;
    proceedMode_ = false;
    routeCompleted_ = false;
    behaviorState_ = TrafficBehaviorState::FollowLane;

    if (config_.initialState.has_value()) {
        state_ = model_.clampState(*config_.initialState);
    } else {
        vehicle::VehicleState start{};
        start.x = waypoints_.front().x;
        start.y = waypoints_.front().y;
        const double dx = waypoints_[1].x - waypoints_[0].x;
        const double dy = waypoints_[1].y - waypoints_[0].y;
        start.heading = std::atan2(dy, dx);
        state_ = model_.clampState(start);
    }
}

bool TrafficVehicle::isNearIntersectionTurn() const noexcept {
    if (waypoints_.size() < 3) {
        return false;
    }

    for (std::size_t i = 1; i + 1 < waypoints_.size(); ++i) {
        const double dist = std::hypot(waypoints_[i].x - state_.x, waypoints_[i].y - state_.y);
        if (dist < 9.5) {
            const double inHeading = std::atan2(waypoints_[i].y - waypoints_[i - 1].y,
                                                waypoints_[i].x - waypoints_[i - 1].x);
            const double outHeading = std::atan2(waypoints_[i + 1].y - waypoints_[i].y,
                                                 waypoints_[i + 1].x - waypoints_[i].x);
            const double turnAngle = std::abs(
                physics::KinematicBicycleModel::normalizeAngle(outHeading - inHeading)
            );
            if (turnAngle > 0.25) {
                return true;
            }
        }
    }
    return false;
}

void TrafficVehicle::update(double dt,
                            const world::RoadGraph& graph,
                            const std::vector<world::TrafficLight>& trafficLights,
                            const std::vector<TrafficVehicle>& allTrafficVehicles,
                            const vehicle::VehicleState& egoState,
                            double egoLength,
                            double egoWidth,
                            bool v2vYield) {
    if (dt <= 0.0 || waypoints_.size() < 2) {
        return;
    }

    // Handle loop wrap-around when near final segment, or non-loop completion
    const double distToEnd = std::hypot(waypoints_.back().x - state_.x, waypoints_.back().y - state_.y);
    const std::size_t lastSeg = waypoints_.size() - 2;
    if (distToEnd <= 2.6 && purePursuit_.closestSegmentIndex() >= (lastSeg > 0 ? lastSeg - 1 : 0)) {
        if (config_.loopRoute) {
            purePursuit_.reset();
        } else {
            routeCompleted_ = true;
        }
    }

    if (routeCompleted_) {
        behaviorState_ = TrafficBehaviorState::FollowLane;
        state_ = model_.step(state_, vehicle::ControlCommand{.throttle = 0.0, .brake = 1.0, .targetSteeringAngle = 0.0}, dt);
        return;
    }

    const control::PurePursuitOutput ppOut = purePursuit_.compute(state_, waypoints_);
    double targetSpeed = config_.desiredSpeed * speedJitterFactor_;
    TrafficBehaviorState nextBehavior = TrafficBehaviorState::FollowLane;

    const double cosH = std::cos(state_.heading);
    const double sinH = std::sin(state_.heading);

    // 1. Check upcoming intersection turns
    if (isNearIntersectionTurn()) {
        nextBehavior = TrafficBehaviorState::TurnAtIntersection;
        targetSpeed = std::min(targetSpeed, 5.2);
    }

    // 2. Check traffic lights along approach heading
    bool holdingForRedLight = false;
    for (const auto& light : trafficLights) {
        const auto& lcfg = light.config();
        const double headingDiff = std::abs(
            physics::KinematicBicycleModel::normalizeAngle(state_.heading - lcfg.approachHeading)
        );
        if (headingDiff > 0.75) {
            continue;
        }

        const double dx = lcfg.stopLinePosition.x - state_.x;
        const double dy = lcfg.stopLinePosition.y - state_.y;
        const double localX =  dx * cosH + dy * sinH;
        const double localY = -dx * sinH + dy * cosH;

        if (localX >= -0.5 && localX <= 22.0 && std::abs(localY) <= 3.5) {
            const world::SignalPhase phase = light.phase();
            const bool mustStop = (phase == world::SignalPhase::Red) ||
                                  (phase == world::SignalPhase::Yellow && localX > 3.5);
            if (mustStop) {
                holdingForRedLight = true;
                stoppedAtLight_ = true;
                proceedMode_ = false;
                greenWaitTimer_ = 0.0;
                nextBehavior = TrafficBehaviorState::StopAtRedLight;

                const double stopBuffer = 0.5 * config_.length + 0.6;
                const double distToStop = std::max(0.0, localX - stopBuffer);
                const double maxStopSpeed = std::sqrt(2.0 * 3.0 * distToStop);
                targetSpeed = std::min(targetSpeed, maxStopSpeed);
                if (distToStop <= 0.35) {
                    targetSpeed = 0.0;
                }
                break;
            } else if (phase == world::SignalPhase::Green && stoppedAtLight_) {
                proceedMode_ = true;
                stoppedAtLight_ = false;
            }
        }
    }

    if (!holdingForRedLight && proceedMode_) {
        nextBehavior = TrafficBehaviorState::ProceedAtGreenLight;
        greenWaitTimer_ += dt;
        if (greenWaitTimer_ < greenReactionDelay_) {
            targetSpeed = 0.0;
        } else if (greenWaitTimer_ > greenReactionDelay_ + 1.5) {
            proceedMode_ = false;
        }
    }

    // 3. Car-following / obstacle gap check (MaintainSafeDistance)
    double minForwardGap = std::numeric_limits<double>::infinity();
    const auto inspectEntity = [&](const world::Vec2& pos, double otherLen, double otherWid) {
        const double dx = pos.x - state_.x;
        const double dy = pos.y - state_.y;
        const double localX =  dx * cosH + dy * sinH;
        const double localY = -dx * sinH + dy * cosH;

        const double lateralCorridor = 0.5 * (config_.width + otherWid) + 0.6;
        if (localX > 0.0 && localX < 28.0 && std::abs(localY) <= lateralCorridor) {
            const double bumperGap = localX - 0.5 * (config_.length + otherLen);
            minForwardGap = std::min(minForwardGap, bumperGap);
        }
    };

    inspectEntity(world::Vec2{egoState.x, egoState.y}, egoLength, egoWidth);
    for (const auto& other : allTrafficVehicles) {
        if (other.id() == config_.id) {
            continue;
        }
        inspectEntity(world::Vec2{other.state().x, other.state().y}, other.config().length, other.config().width);
    }
    for (const auto& obs : graph.staticObstacles()) {
        inspectEntity(obs.position, obs.length, obs.width);
    }

    const double requiredGap = config_.minFollowingGap + config_.safeTimeHeadway * std::max(0.0, state_.speed);
    if (minForwardGap < requiredGap + 7.5 && !holdingForRedLight) {
        nextBehavior = TrafficBehaviorState::MaintainSafeDistance;
        if (minForwardGap <= config_.minFollowingGap * 0.7) {
            targetSpeed = 0.0;
        } else {
            const double scale = std::clamp(
                (minForwardGap - config_.minFollowingGap * 0.7) /
                std::max(1.0, requiredGap + 7.5 - config_.minFollowingGap * 0.7),
                0.0,
                1.0
            );
            targetSpeed = std::min(targetSpeed, config_.desiredSpeed * scale);
        }
    }

    if (v2vYield && !holdingForRedLight) {
        const double distFromCenter = std::hypot(state_.x, state_.y);
        const double projTowardCenter =
            ((-state_.x * cosH) + (-state_.y * sinH)) / std::max(distFromCenter, 1e-6);
        if (projTowardCenter > 0.30 && distFromCenter >= 6.5 && distFromCenter <= 13.5) {
            nextBehavior = TrafficBehaviorState::MaintainSafeDistance;
            if (distFromCenter <= 10.5) {
                targetSpeed = 0.0;
            } else {
                targetSpeed = std::min(targetSpeed, 2.6);
            }
        }
    }

    behaviorState_ = nextBehavior;

    vehicle::ControlCommand cmd{};
    cmd.targetSteeringAngle = ppOut.steeringAngle;
    if (targetSpeed <= 0.05 && state_.speed <= 0.35) {
        cmd.throttle = 0.0;
        cmd.brake = 1.0;
    } else {
        const double accelCmd = speedPid_.update(targetSpeed - state_.speed, dt);
        cmd.throttle = accelCmd >= 0.0 ? std::clamp(accelCmd / 3.5, 0.0, 1.0) : 0.0;
        cmd.brake = accelCmd < 0.0 ? std::clamp(-accelCmd / 8.0, 0.0, 1.0) : 0.0;
    }

    const vehicle::VehicleState candidate = model_.step(state_, cmd, dt);

    // Prevent traffic vehicle from tunneling through static obstacles or other vehicles
    const safety::OrientedBox candBox = safety::OrientedBox::fromVehicleState(candidate, config_.length, config_.width);
    bool blocked = safety::CollisionDetector::intersects(
        candBox,
        safety::OrientedBox::fromVehicleState(egoState, egoLength, egoWidth)
    );
    if (!blocked) {
        for (const auto& obs : graph.staticObstacles()) {
            if (safety::CollisionDetector::intersects(candBox, safety::OrientedBox::fromObstacle(obs))) {
                blocked = true;
                break;
            }
        }
    }
    if (!blocked) {
        for (const auto& other : allTrafficVehicles) {
            if (other.id() == config_.id) {
                continue;
            }
            if (safety::CollisionDetector::intersects(
                    candBox,
                    safety::OrientedBox::fromVehicleState(other.state(), other.config().length, other.config().width))) {
                blocked = true;
                break;
            }
        }
    }

    if (blocked) {
        state_.speed = 0.0;
        state_.acceleration = 0.0;
    } else {
        state_ = candidate;
    }
}

std::uint64_t TrafficVehicle::id() const noexcept {
    return config_.id;
}

TrafficBehaviorState TrafficVehicle::behaviorState() const noexcept {
    return behaviorState_;
}

const TrafficVehicleConfig& TrafficVehicle::config() const noexcept {
    return config_;
}

const vehicle::VehicleState& TrafficVehicle::state() const noexcept {
    return state_;
}

const std::vector<world::Vec2>& TrafficVehicle::routeWaypoints() const noexcept {
    return waypoints_;
}

} // namespace autosimx::traffic
