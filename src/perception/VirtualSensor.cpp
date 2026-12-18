#include "autosimx/perception/VirtualSensor.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <unordered_map>

namespace autosimx::perception {

namespace {

struct TargetBox {
    std::uint64_t id{0};
    world::Vec2 center{};
    double length{0.0};
    double width{0.0};
    double heading{0.0};
    bool isVehicle{false};
};

/**
 * @brief Exact 2D ray vs oriented bounding box intersection.
 * @return Distance along unit ray [0, maxRange] if hit, std::nullopt otherwise.
 */
std::optional<double> intersectRayObb(const world::Vec2& origin,
                                      double rayDirX,
                                      double rayDirY,
                                      double maxRange,
                                      const TargetBox& box) noexcept {
    const double cosH = std::cos(box.heading);
    const double sinH = std::sin(box.heading);

    // Transform ray origin and direction into box local coordinates
    const double dx = origin.x - box.center.x;
    const double dy = origin.y - box.center.y;
    const double ox =  dx * cosH + dy * sinH;
    const double oy = -dx * sinH + dy * cosH;

    const double rx =  rayDirX * cosH + rayDirY * sinH;
    const double ry = -rayDirX * sinH + rayDirY * cosH;

    const double halfL = 0.5 * box.length;
    const double halfW = 0.5 * box.width;

    double tMin = 0.0;
    double tMax = maxRange;

    constexpr double kEps = 1e-9;

    // X slab
    if (std::abs(rx) < kEps) {
        if (ox < -halfL || ox > halfL) {
            return std::nullopt;
        }
    } else {
        double t1 = (-halfL - ox) / rx;
        double t2 = ( halfL - ox) / rx;
        if (t1 > t2) {
            std::swap(t1, t2);
        }
        tMin = std::max(tMin, t1);
        tMax = std::min(tMax, t2);
        if (tMin > tMax) {
            return std::nullopt;
        }
    }

    // Y slab
    if (std::abs(ry) < kEps) {
        if (oy < -halfW || oy > halfW) {
            return std::nullopt;
        }
    } else {
        double t1 = (-halfW - oy) / ry;
        double t2 = ( halfW - oy) / ry;
        if (t1 > t2) {
            std::swap(t1, t2);
        }
        tMin = std::max(tMin, t1);
        tMax = std::min(tMax, t2);
        if (tMin > tMax) {
            return std::nullopt;
        }
    }

    if (tMin >= 0.0 && tMin <= maxRange) {
        return tMin;
    }
    return std::nullopt;
}

} // namespace

VirtualSensor::VirtualSensor(VirtualSensorConfig config)
    : config_(config) {
    if (!config_.isValid()) {
        throw std::invalid_argument("VirtualSensorConfig contains invalid parameters.");
    }
}

SensorScan VirtualSensor::scan(const vehicle::VehicleState& egoState,
                               const std::vector<world::StaticObstacle>& staticObstacles,
                               const std::vector<vehicle::VehicleState>& otherVehicles,
                               double otherVehicleLength,
                               double otherVehicleWidth) const {
    SensorScan result{};
    result.rays.reserve(config_.rayCount);

    std::vector<TargetBox> targets;
    targets.reserve(staticObstacles.size() + otherVehicles.size());

    for (const auto& obs : staticObstacles) {
        targets.push_back(TargetBox{
            .id = obs.id,
            .center = obs.position,
            .length = obs.length,
            .width = obs.width,
            .heading = obs.heading,
            .isVehicle = false
        });
    }

    std::uint64_t syntheticVehicleId = 1'000'000ULL;
    for (const auto& veh : otherVehicles) {
        targets.push_back(TargetBox{
            .id = syntheticVehicleId++,
            .center = world::Vec2{veh.x, veh.y},
            .length = otherVehicleLength,
            .width = otherVehicleWidth,
            .heading = veh.heading,
            .isVehicle = true
        });
    }

    const world::Vec2 origin{egoState.x, egoState.y};
    const double halfFov = 0.5 * config_.fieldOfView;
    const double stepAngle = config_.fieldOfView / static_cast<double>(config_.rayCount - 1);

    std::unordered_map<std::uint64_t, DetectedObstacle> seenMap;

    for (std::size_t i = 0; i < config_.rayCount; ++i) {
        const double localAngle = -halfFov + static_cast<double>(i) * stepAngle;
        const double worldAngle = egoState.heading + localAngle;
        const double dirX = std::cos(worldAngle);
        const double dirY = std::sin(worldAngle);

        double bestDist = config_.maxRange;
        const TargetBox* bestTarget = nullptr;

        for (const auto& target : targets) {
            if (const auto hitDist = intersectRayObb(origin, dirX, dirY, bestDist, target)) {
                if (*hitDist <= bestDist) {
                    bestDist = *hitDist;
                    bestTarget = &target;
                }
            }
        }

        const bool hit = (bestTarget != nullptr);
        result.rays.push_back(SensorRayHit{
            .angleLocal = localAngle,
            .distance = bestDist,
            .hitPoint = world::Vec2{origin.x + bestDist * dirX, origin.y + bestDist * dirY},
            .hit = hit,
            .obstacleId = hit ? bestTarget->id : 0
        });

        if (hit) {
            auto it = seenMap.find(bestTarget->id);
            if (it == seenMap.end()) {
                seenMap.emplace(bestTarget->id, DetectedObstacle{
                    .obstacleId = bestTarget->id,
                    .center = bestTarget->center,
                    .length = bestTarget->length,
                    .width = bestTarget->width,
                    .heading = bestTarget->heading,
                    .distance = bestDist,
                    .bearingLocal = localAngle,
                    .isVehicle = bestTarget->isVehicle
                });
            } else if (bestDist < it->second.distance) {
                it->second.distance = bestDist;
                it->second.bearingLocal = localAngle;
            }
        }
    }

    result.detectedObstacles.reserve(seenMap.size());
    for (auto& [id, obs] : seenMap) {
        (void)id;
        result.detectedObstacles.push_back(obs);
    }
    std::sort(result.detectedObstacles.begin(), result.detectedObstacles.end(),
              [](const DetectedObstacle& a, const DetectedObstacle& b) {
                  return a.distance < b.distance;
              });

    return result;
}

const VirtualSensorConfig& VirtualSensor::config() const noexcept {
    return config_;
}

} // namespace autosimx::perception
