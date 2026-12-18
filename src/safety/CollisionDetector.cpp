#include "autosimx/safety/CollisionDetector.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace autosimx::safety {

namespace {

double dot(const world::Vec2& a, const world::Vec2& b) noexcept {
    return a.x * b.x + a.y * b.y;
}

double pointToSegmentDistanceSq(const world::Vec2& p,
                                const world::Vec2& a,
                                const world::Vec2& b) noexcept {
    const double abx = b.x - a.x;
    const double aby = b.y - a.y;
    const double abLenSq = abx * abx + aby * aby;
    if (abLenSq <= 1e-12) {
        const double dx = p.x - a.x;
        const double dy = p.y - a.y;
        return dx * dx + dy * dy;
    }
    const double t = std::clamp(((p.x - a.x) * abx + (p.y - a.y) * aby) / abLenSq, 0.0, 1.0);
    const double cx = a.x + t * abx;
    const double cy = a.y + t * aby;
    const double dx = p.x - cx;
    const double dy = p.y - cy;
    return dx * dx + dy * dy;
}

} // namespace

std::array<world::Vec2, 4> OrientedBox::corners() const noexcept {
    const double c = std::cos(heading);
    const double s = std::sin(heading);
    const double lx = halfLength * c;
    const double ly = halfLength * s;
    const double wx = -halfWidth * s;
    const double wy =  halfWidth * c;

    return {{
        world::Vec2{center.x + lx + wx, center.y + ly + wy}, // front-left
        world::Vec2{center.x + lx - wx, center.y + ly - wy}, // front-right
        world::Vec2{center.x - lx - wx, center.y - ly - wy}, // rear-right
        world::Vec2{center.x - lx + wx, center.y - ly + wy}  // rear-left
    }};
}

OrientedBox OrientedBox::fromVehicleState(const vehicle::VehicleState& state,
                                          double length,
                                          double width) noexcept {
    return OrientedBox{
        .center = world::Vec2{state.x, state.y},
        .halfLength = 0.5 * length,
        .halfWidth = 0.5 * width,
        .heading = state.heading
    };
}

OrientedBox OrientedBox::fromObstacle(const world::StaticObstacle& obstacle) noexcept {
    return OrientedBox{
        .center = obstacle.position,
        .halfLength = 0.5 * obstacle.length,
        .halfWidth = 0.5 * obstacle.width,
        .heading = obstacle.heading
    };
}

OrientedBox OrientedBox::fromDetectedObstacle(const perception::DetectedObstacle& obstacle) noexcept {
    return OrientedBox{
        .center = obstacle.center,
        .halfLength = 0.5 * obstacle.length,
        .halfWidth = 0.5 * obstacle.width,
        .heading = obstacle.heading
    };
}

CollisionDetector::CollisionDetector(SafetyConfig config)
    : config_(config) {
    if (!config_.isValid()) {
        throw std::invalid_argument("SafetyConfig contains invalid safety thresholds.");
    }
}

bool CollisionDetector::intersects(const OrientedBox& a, const OrientedBox& b) noexcept {
    const world::Vec2 aAxisX{std::cos(a.heading), std::sin(a.heading)};
    const world::Vec2 aAxisY{-aAxisX.y, aAxisX.x};

    const world::Vec2 bAxisX{std::cos(b.heading), std::sin(b.heading)};
    const world::Vec2 bAxisY{-bAxisX.y, bAxisX.x};

    const world::Vec2 d{b.center.x - a.center.x, b.center.y - a.center.y};

    const std::array<world::Vec2, 4> axes{aAxisX, aAxisY, bAxisX, bAxisY};
    for (const auto& axis : axes) {
        const double dist = std::abs(dot(d, axis));
        const double projA = a.halfLength * std::abs(dot(aAxisX, axis)) +
                             a.halfWidth  * std::abs(dot(aAxisY, axis));
        const double projB = b.halfLength * std::abs(dot(bAxisX, axis)) +
                             b.halfWidth  * std::abs(dot(bAxisY, axis));
        if (dist > projA + projB) {
            return false; // Separating axis found
        }
    }
    return true;
}

double CollisionDetector::distanceBetween(const OrientedBox& a, const OrientedBox& b) noexcept {
    if (intersects(a, b)) {
        return 0.0;
    }

    const auto cornersA = a.corners();
    const auto cornersB = b.corners();

    double minDistSq = std::numeric_limits<double>::infinity();

    for (std::size_t i = 0; i < 4; ++i) {
        const auto& b0 = cornersB[i];
        const auto& b1 = cornersB[(i + 1) % 4];
        for (const auto& pa : cornersA) {
            minDistSq = std::min(minDistSq, pointToSegmentDistanceSq(pa, b0, b1));
        }

        const auto& a0 = cornersA[i];
        const auto& a1 = cornersA[(i + 1) % 4];
        for (const auto& pb : cornersB) {
            minDistSq = std::min(minDistSq, pointToSegmentDistanceSq(pb, a0, a1));
        }
    }

    return std::sqrt(minDistSq);
}

SafetyAssessment CollisionDetector::evaluate(
    const vehicle::VehicleState& egoState,
    double vehicleLength,
    double vehicleWidth,
    double maxDeceleration,
    const std::vector<world::StaticObstacle>& worldObstacles,
    const std::vector<perception::DetectedObstacle>& sensedObstacles) const noexcept {
    SafetyAssessment assessment{};
    const OrientedBox egoBox = OrientedBox::fromVehicleState(egoState, vehicleLength, vehicleWidth);

    double bestDist = std::numeric_limits<double>::infinity();

    // 1. Ground-truth OBB collision check against world static obstacles
    for (const auto& obs : worldObstacles) {
        const OrientedBox obsBox = OrientedBox::fromObstacle(obs);
        const double dist = distanceBetween(egoBox, obsBox);
        if (dist < bestDist) {
            bestDist = dist;
            assessment.criticalObstacleId = obs.id;
            assessment.hasObstacleDistance = true;
        }
        if (dist <= 0.0) {
            assessment.colliding = true;
            assessment.emergencyBrakeRequired = true;
            assessment.minObstacleDistance = 0.0;
            assessment.criticalObstacleId = obs.id;
            assessment.hasObstacleDistance = true;
            return assessment;
        }
    }

    if (assessment.hasObstacleDistance) {
        assessment.minObstacleDistance = bestDist;
    }

    // 2. Forward swept-corridor AEB evaluation over sensed obstacles (also holds brake at standstill near obstacle)
    if (egoState.speed >= 0.0 && maxDeceleration > 0.0) {
        const double effDecel = config_.aebDecelerationFactor * maxDeceleration;
        const double stoppingDist = (egoState.speed * egoState.speed) / (2.0 * effDecel);
        const double corridorReach = stoppingDist + config_.emergencyStopBuffer;

        // Swept OBB extending from ego front bumper ahead by corridorReach
        const double forwardCenterOffset = 0.5 * corridorReach;
        const OrientedBox forwardCorridor{
            .center = world::Vec2{
                egoState.x + forwardCenterOffset * std::cos(egoState.heading),
                egoState.y + forwardCenterOffset * std::sin(egoState.heading)
            },
            .halfLength = 0.5 * (vehicleLength + corridorReach),
            .halfWidth = 0.5 * vehicleWidth + config_.forwardCorridorPadding,
            .heading = egoState.heading
        };

        for (const auto& obs : sensedObstacles) {
            const OrientedBox obsBox = OrientedBox::fromDetectedObstacle(obs);
            if (intersects(forwardCorridor, obsBox)) {
                assessment.emergencyBrakeRequired = true;
                assessment.criticalObstacleId = obs.obstacleId;
                break;
            }
        }
    }

    return assessment;
}

const SafetyConfig& CollisionDetector::config() const noexcept {
    return config_;
}

} // namespace autosimx::safety
