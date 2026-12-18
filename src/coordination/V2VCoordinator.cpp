#include "autosimx/coordination/V2VCoordinator.hpp"
#include "autosimx/physics/KinematicBicycleModel.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace autosimx::coordination {

V2VCoordinator::V2VCoordinator(V2VConfig config)
    : config_(config) {}

void V2VCoordinator::reset() noexcept {
    lastMessages_.clear();
    yieldTimers_.clear();
    releaseGraceTimers_.clear();
}

std::string V2VCoordinator::signalToString(V2VSignal signal) {
    switch (signal) {
    case V2VSignal::Proceed:      return "PROCEED";
    case V2VSignal::Yielding:     return "YIELD";
    case V2VSignal::Stopping:     return "STOP";
    case V2VSignal::Turning:      return "TURN";
    case V2VSignal::ChangingPath: return "REROUTE";
    }
    return "PROCEED";
}

std::string V2VCoordinator::turnToString(TurnIntent turn) {
    switch (turn) {
    case TurnIntent::Straight: return "Straight";
    case TurnIntent::Left:     return "Left";
    case TurnIntent::Right:    return "Right";
    }
    return "Straight";
}

TurnIntent V2VCoordinator::classifyTurn(const vehicle::VehicleState& state,
                                        const std::vector<world::Vec2>& path) const noexcept {
    if (path.size() < 2) {
        return TurnIntent::Straight;
    }

    // Find point ~14 m ahead along path relative to ego position
    std::size_t bestIdx = 0;
    double bestDistSq = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < path.size(); ++i) {
        const double dx = path[i].x - state.x;
        const double dy = path[i].y - state.y;
        const double dSq = dx * dx + dy * dy;
        if (dSq < bestDistSq) {
            bestDistSq = dSq;
            bestIdx = i;
        }
    }

    double accum = 0.0;
    world::Vec2 lookPt = path.back();
    for (std::size_t i = bestIdx; i + 1 < path.size(); ++i) {
        const double seg = std::hypot(path[i + 1].x - path[i].x, path[i + 1].y - path[i].y);
        accum += seg;
        if (accum >= 12.0) {
            lookPt = path[i + 1];
            break;
        }
    }

    const double targetBearing = std::atan2(lookPt.y - state.y, lookPt.x - state.x);
    const double diff = physics::KinematicBicycleModel::normalizeAngle(targetBearing - state.heading);

    if (diff > 0.30) {
        return TurnIntent::Left;
    }
    if (diff < -0.30) {
        return TurnIntent::Right;
    }
    return TurnIntent::Straight;
}

double V2VCoordinator::computeEtaToConflict(const vehicle::VehicleState& state) const noexcept {
    const double dx = config_.intersectionCenter.x - state.x;
    const double dy = config_.intersectionCenter.y - state.y;
    const double distToCenter = std::hypot(dx, dy);

    if (distToCenter <= config_.conflictRadius) {
        return 0.0; // Currently inside conflict zone
    }

    // Check if heading toward the intersection center
    const double cosH = std::cos(state.heading);
    const double sinH = std::sin(state.heading);
    const double proj = (dx * cosH + dy * sinH) / std::max(distToCenter, 1e-6);
    if (proj < 0.25) {
        return 99.0; // Moving away from intersection
    }

    const double distToEdge = std::max(0.0, distToCenter - config_.conflictRadius);
    return distToEdge / std::max(std::abs(state.speed), 1.5);
}

std::vector<world::Vec2> V2VCoordinator::sampleForwardPath(
    const vehicle::VehicleState& state,
    const std::vector<world::Vec2>& path) const {
    std::vector<world::Vec2> samples;
    samples.push_back(world::Vec2{state.x, state.y});

    const double horizonDist = std::clamp(std::max(std::abs(state.speed), 3.0) * config_.conflictTimeWindow,
                                          8.0, 24.0);

    if (path.size() < 2) {
        const double cosH = std::cos(state.heading);
        const double sinH = std::sin(state.heading);
        for (int k = 1; k <= 6; ++k) {
            const double d = horizonDist * (static_cast<double>(k) / 6.0);
            samples.push_back(world::Vec2{state.x + d * cosH, state.y + d * sinH});
        }
        return samples;
    }

    // Find closest forward-aligned vertex and sample forward up to horizonDist
    const double cosH = std::cos(state.heading);
    const double sinH = std::sin(state.heading);
    std::size_t bestIdx = 0;
    double bestScore = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        const double mx = path[i].x - state.x;
        const double my = path[i].y - state.y;
        double d = std::hypot(mx, my);
        const double sx = path[i + 1].x - path[i].x;
        const double sy = path[i + 1].y - path[i].y;
        const double slen = std::hypot(sx, sy);
        if (slen > 1e-6 && ((sx * cosH + sy * sinH) / slen) < -0.25) {
            d += 25.0;
        }
        if (d < bestScore) {
            bestScore = d;
            bestIdx = i;
        }
    }

    double covered = 0.0;
    world::Vec2 prev{state.x, state.y};
    for (std::size_t i = bestIdx; i < path.size() && covered < horizonDist; ++i) {
        const double seg = std::hypot(path[i].x - prev.x, path[i].y - prev.y);
        if (seg > 0.25) {
            samples.push_back(path[i]);
            covered += seg;
            prev = path[i];
        }
    }
    return samples;
}

bool V2VCoordinator::pathsConflict(const std::vector<world::Vec2>& pathA,
                                   double headingA,
                                   const std::vector<world::Vec2>& pathB,
                                   double headingB) const noexcept {
    if (pathA.empty() || pathB.empty()) {
        return false;
    }

    // Check crossing or merging proximity near the intersection
    const double headingDiff = std::abs(physics::KinematicBicycleModel::normalizeAngle(headingA - headingB));
    if (headingDiff < 0.35) {
        // Same-direction lane following is handled by longitudinal car-following unless very close
        return false;
    }

    const double threshSq = config_.minSafeSeparation * config_.minSafeSeparation;
    for (const auto& pa : pathA) {
        const double daCenter = std::hypot(pa.x - config_.intersectionCenter.x,
                                           pa.y - config_.intersectionCenter.y);
        if (daCenter > config_.conflictRadius + 2.0) {
            continue;
        }
        for (const auto& pb : pathB) {
            const double dx = pa.x - pb.x;
            const double dy = pa.y - pb.y;
            if (dx * dx + dy * dy <= threshSq) {
                return true;
            }
        }
    }
    return false;
}

std::vector<V2VBroadcastMessage> V2VCoordinator::evaluate(
    const std::vector<V2VAgentInput>& agents,
    double dt) {
    std::vector<V2VBroadcastMessage> messages;
    messages.reserve(agents.size());

    for (const auto& a : agents) {
        V2VBroadcastMessage msg;
        msg.vehicleId = a.vehicleId;
        msg.isEgo = a.isEgo;
        msg.egoIndex = a.egoIndex;
        msg.trafficId = a.trafficId;
        msg.position = world::Vec2{a.state.x, a.state.y};
        msg.speed = a.state.speed;
        msg.heading = a.state.heading;
        msg.intendedTurn = classifyTurn(a.state, a.path);
        msg.etaToIntersectionSeconds = computeEtaToConflict(a.state);
        msg.priority = a.basePriority;
        msg.predictedPath = sampleForwardPath(a.state, a.path);

        if (a.isForcedStop) {
            msg.signal = V2VSignal::Stopping;
        } else if (a.isChangingPath) {
            msg.signal = V2VSignal::ChangingPath;
        } else if (msg.intendedTurn != TurnIntent::Straight && msg.etaToIntersectionSeconds < 1.5) {
            msg.signal = V2VSignal::Turning;
        } else {
            msg.signal = V2VSignal::Proceed;
        }
        messages.push_back(std::move(msg));
    }

    // Resolve pairwise intersection conflicts
    for (std::size_t i = 0; i < messages.size(); ++i) {
        for (std::size_t j = i + 1; j < messages.size(); ++j) {
            auto& a = messages[i];
            auto& b = messages[j];

            if (a.etaToIntersectionSeconds > config_.conflictTimeWindow ||
                b.etaToIntersectionSeconds > config_.conflictTimeWindow) {
                continue;
            }
            if (!pathsConflict(a.predictedPath, a.heading, b.predictedPath, b.heading)) {
                continue;
            }

            // Deadlock fallback check (with grace timer so released vehicle clears intersection)
            const double waitA = yieldTimers_[a.vehicleId];
            const double waitB = yieldTimers_[b.vehicleId];
            const double graceA = releaseGraceTimers_[a.vehicleId];
            const double graceB = releaseGraceTimers_[b.vehicleId];

            bool aWins = false;
            if ((graceA > 0.0) && (graceB <= 0.0)) {
                aWins = true;
            } else if ((graceB > 0.0) && (graceA <= 0.0)) {
                aWins = false;
            } else if (waitA >= config_.maxYieldWaitSeconds && waitB < config_.maxYieldWaitSeconds) {
                aWins = true;
            } else if (waitB >= config_.maxYieldWaitSeconds && waitA < config_.maxYieldWaitSeconds) {
                aWins = false;
            } else if (a.etaToIntersectionSeconds <= 0.0 && b.etaToIntersectionSeconds > 0.0) {
                aWins = true;
            } else if (b.etaToIntersectionSeconds <= 0.0 && a.etaToIntersectionSeconds > 0.0) {
                aWins = false;
            } else if (std::abs(a.etaToIntersectionSeconds - b.etaToIntersectionSeconds) > config_.etaTieMargin) {
                aWins = (a.etaToIntersectionSeconds < b.etaToIntersectionSeconds);
            } else if (a.priority != b.priority) {
                aWins = (a.priority > b.priority);
            } else {
                aWins = (a.vehicleId < b.vehicleId);
            }

            auto& winner = aWins ? a : b;
            auto& loser = aWins ? b : a;

            // Only force yield on a vehicle that hasn't already entered deep inside the box
            // unless both are at the edge; prevents freezing mid-intersection.
            if (loser.etaToIntersectionSeconds > 0.05 &&
                loser.signal != V2VSignal::Stopping &&
                loser.signal != V2VSignal::ChangingPath) {
                loser.signal = V2VSignal::Yielding;
                loser.yieldToId = winner.vehicleId;

                std::ostringstream oss;
                oss << std::fixed << std::setprecision(1)
                    << loser.vehicleId << " yielding to " << winner.vehicleId
                    << " (ETA " << winner.etaToIntersectionSeconds << "s < "
                    << loser.etaToIntersectionSeconds << "s)";
                loser.reason = oss.str();
            }
        }
    }

    // Update anti-deadlock yield timers and release grace periods
    if (dt > 0.0) {
        constexpr double kReleaseGraceSeconds = 2.5;
        for (const auto& msg : messages) {
            auto& grace = releaseGraceTimers_[msg.vehicleId];
            if (grace > 0.0) {
                grace = std::max(0.0, grace - dt);
            }

            if (msg.signal == V2VSignal::Yielding) {
                yieldTimers_[msg.vehicleId] += dt;
            } else {
                if (yieldTimers_[msg.vehicleId] >= config_.maxYieldWaitSeconds) {
                    grace = kReleaseGraceSeconds;
                }
                yieldTimers_[msg.vehicleId] = 0.0;
            }
        }
    }

    lastMessages_ = messages;
    return messages;
}

const std::vector<V2VBroadcastMessage>& V2VCoordinator::lastMessages() const noexcept {
    return lastMessages_;
}

} // namespace autosimx::coordination
