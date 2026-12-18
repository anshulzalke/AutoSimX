#include "autosimx/control/PurePursuitController.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>

namespace autosimx::control {

namespace {

constexpr double kMinDistanceFloor = 1e-3;

double distanceSq(const world::Vec2& a, const world::Vec2& b) noexcept {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    return dx * dx + dy * dy;
}

world::Vec2 closestPointOnSegment(const world::Vec2& p,
                                  const world::Vec2& a,
                                  const world::Vec2& b) noexcept {
    const double abx = b.x - a.x;
    const double aby = b.y - a.y;
    const double abLenSq = abx * abx + aby * aby;
    if (abLenSq <= 1e-12) {
        return a;
    }
    const double apx = p.x - a.x;
    const double apy = p.y - a.y;
    const double t = std::clamp((apx * abx + apy * aby) / abLenSq, 0.0, 1.0);
    return world::Vec2{a.x + t * abx, a.y + t * aby};
}

std::optional<world::Vec2> furthestCircleSegmentIntersection(const world::Vec2& center,
                                                           double radius,
                                                           const world::Vec2& a,
                                                           const world::Vec2& b) noexcept {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double fx = a.x - center.x;
    const double fy = a.y - center.y;

    const double A = dx * dx + dy * dy;
    if (A <= 1e-12) {
        return std::nullopt;
    }
    const double B = 2.0 * (fx * dx + fy * dy);
    const double C = (fx * fx + fy * fy) - radius * radius;

    const double discriminant = B * B - 4.0 * A * C;
    if (discriminant < 0.0) {
        return std::nullopt;
    }

    const double sqrtDisc = std::sqrt(discriminant);
    const double denom = 2.0 * A;
    const double t1 = (-B - sqrtDisc) / denom;
    const double t2 = (-B + sqrtDisc) / denom;

    // Prefer the intersection further forward along the directed segment [a -> b]
    if (t2 >= 0.0 && t2 <= 1.0) {
        return world::Vec2{a.x + t2 * dx, a.y + t2 * dy};
    }
    if (t1 >= 0.0 && t1 <= 1.0) {
        return world::Vec2{a.x + t1 * dx, a.y + t1 * dy};
    }
    return std::nullopt;
}

} // namespace

PurePursuitController::PurePursuitController(PurePursuitConfig config)
    : config_(config) {
    if (!config_.isValid()) {
        throw std::invalid_argument("PurePursuitConfig contains invalid parameters.");
    }
}

void PurePursuitController::reset() noexcept {
    lastClosestSegment_ = 0;
}

PurePursuitOutput PurePursuitController::compute(const vehicle::VehicleState& state,
                                                 const std::vector<world::Vec2>& path) {
    PurePursuitOutput output{};
    if (path.empty()) {
        return output;
    }

    const world::Vec2 pos{state.x, state.y};

    if (path.size() == 1) {
        output.lookAheadPoint = path.front();
        output.hasTarget = true;
    } else {
        // 1. Find closest segment starting from lastClosestSegment_ with local-arc & heading awareness
        const std::size_t maxSegIdx = path.size() - 2;
        if (lastClosestSegment_ > maxSegIdx) {
            lastClosestSegment_ = maxSegIdx;
        }

        const double cosH = std::cos(state.heading);
        const double sinH = std::sin(state.heading);

        std::size_t closestSeg = lastClosestSegment_;
        double bestCost = std::numeric_limits<double>::infinity();
        world::Vec2 bestProjected = path[closestSeg];

        const bool initialSearch = (lastClosestSegment_ == 0);
        const double maxSearchArc = std::max(config_.maxLookAhead * 3.0, 30.0);
        double searchArc = 0.0;

        for (std::size_t i = lastClosestSegment_; i <= maxSegIdx; ++i) {
            const world::Vec2& a = path[i];
            const world::Vec2& b = path[i + 1];
            const double segLen = std::hypot(b.x - a.x, b.y - a.y);

            const world::Vec2 proj = closestPointOnSegment(pos, a, b);
            const double dist = std::sqrt(distanceSq(pos, proj));

            double cost = dist;
            if (segLen > 1e-6) {
                const double dirDot = ((b.x - a.x) * cosH + (b.y - a.y) * sinH) / segLen;
                if (dirDot < -0.25) {
                    // Strongly penalize opposite-direction return segments when another valid lane exists
                    cost += 8.0;
                }
            }

            if (cost <= bestCost) {
                bestCost = cost;
                closestSeg = i;
                bestProjected = proj;
            }

            if (i > lastClosestSegment_) {
                searchArc += segLen;
            }
            if (!initialSearch && i >= closestSeg + 2 && searchArc > maxSearchArc) {
                break;
            }
        }
        lastClosestSegment_ = closestSeg;

        // 2. Adaptive look-ahead distance guarded by minLookAhead floor
        const double lookAhead = std::clamp(
            config_.minLookAhead + config_.lookAheadGain * std::abs(state.speed),
            config_.minLookAhead,
            config_.maxLookAhead
        );

        // 3. Find look-ahead intersection bounded along the forward path arc
        //    so opposite return lanes across a divider are never hijacked.
        std::optional<world::Vec2> target;
        double forwardArc = 0.0;
        const double maxForwardScanArc = lookAhead * 2.2 + 3.0;
        for (std::size_t i = closestSeg; i <= maxSegIdx; ++i) {
            const world::Vec2 segStart = (i == closestSeg) ? bestProjected : path[i];
            const double segRem = std::hypot(path[i + 1].x - segStart.x, path[i + 1].y - segStart.y);
            if (i > closestSeg + 1 && forwardArc > maxForwardScanArc) {
                break;
            }
            if (auto hit = furthestCircleSegmentIntersection(pos, lookAhead, segStart, path[i + 1])) {
                target = hit;
            }
            forwardArc += segRem;
        }

        if (target.has_value()) {
            output.lookAheadPoint = *target;
        } else {
            // If goal is within look-ahead circle, aim at final waypoint; otherwise track furthest visible vertex
            const double distToGoalSq = distanceSq(pos, path.back());
            if (distToGoalSq <= lookAhead * lookAhead) {
                output.lookAheadPoint = path.back();
            } else {
                output.lookAheadPoint = path[closestSeg + 1];
            }
        }
        output.hasTarget = true;
    }

    // 4. Transform look-ahead target into vehicle local frame (+X forward, +Y left)
    const double dx = output.lookAheadPoint.x - state.x;
    const double dy = output.lookAheadPoint.y - state.y;
    const double cosH = std::cos(state.heading);
    const double sinH = std::sin(state.heading);

    const double localX =  dx * cosH + dy * sinH;
    const double localY = -dx * sinH + dy * cosH;

    const double dist = std::sqrt(localX * localX + localY * localY);
    if (dist < kMinDistanceFloor) {
        output.steeringAngle = 0.0;
        return output;
    }

    const double safeLookAhead = std::max(dist, std::max(config_.minLookAhead * 0.25, kMinDistanceFloor));
    double rawSteer = 0.0;
    if (localX < 0.0) {
        rawSteer = (localY >= 0.0) ? config_.maxSteeringAngle : -config_.maxSteeringAngle;
    } else {
        const double alpha = std::atan2(localY, localX);
        rawSteer = std::atan2(2.0 * config_.wheelbase * std::sin(alpha), safeLookAhead);
    }

    output.steeringAngle = std::clamp(
        rawSteer,
        -config_.maxSteeringAngle,
        config_.maxSteeringAngle
    );
    return output;
}

const PurePursuitConfig& PurePursuitController::config() const noexcept {
    return config_;
}

} // namespace autosimx::control
