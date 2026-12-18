#pragma once

#include "autosimx/control/PIDController.hpp"
#include "autosimx/control/PurePursuitController.hpp"
#include "autosimx/physics/KinematicBicycleModel.hpp"
#include "autosimx/vehicle/VehicleState.hpp"
#include "autosimx/world/RoadGraph.hpp"
#include "autosimx/world/TrafficLight.hpp"

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace autosimx::traffic {

/**
 * @brief Finite state machine states for simulated background traffic vehicles.
 */
enum class TrafficBehaviorState {
    FollowLane,
    MaintainSafeDistance,
    StopAtRedLight,
    ProceedAtGreenLight,
    TurnAtIntersection
};

/**
 * @brief Configuration parameters for a deterministic traffic vehicle (SI units).
 */
struct TrafficVehicleConfig {
    std::uint64_t id{1};
    std::string label{};
    std::vector<world::NodeId> routeNodes{};
    std::vector<world::Vec2> waypoints{}; ///< Optional explicit world-space lane waypoints
    bool loopRoute{true};
    double desiredSpeed{8.0};    ///< Nominal lane speed [m/s]
    double length{4.4};          ///< Vehicle body length [m]
    double width{1.9};           ///< Vehicle body width [m]
    double wheelbase{2.65};      ///< Axle wheelbase [m]
    double safeTimeHeadway{1.4}; ///< Time headway for car-following [s]
    double minFollowingGap{4.5}; ///< Minimum standstill gap [m]
    double laneOffsetMeters{0.0}; ///< Optional right-hand lane offset [m]
    std::uint32_t seed{42};      ///< Fixed RNG seed for deterministic behavior
    std::optional<vehicle::VehicleState> initialState{};

    [[nodiscard]] bool isValid(const world::RoadGraph& graph) const noexcept;
};

/**
 * @brief Autonomous background traffic agent driven by a deterministic FSM and bicycle kinematics.
 */
class TrafficVehicle {
public:
    /**
     * @brief Constructs a traffic vehicle on `graph`.
     * @throws std::invalid_argument if config is invalid for `graph`.
     */
    TrafficVehicle(TrafficVehicleConfig config, const world::RoadGraph& graph);

    /**
     * @brief Resets vehicle pose, controllers, FSM state, and RNG sequence from seed.
     */
    void reset(const world::RoadGraph& graph);

    /**
     * @brief Advances traffic vehicle state by dt seconds.
     */
    void update(double dt,
                const world::RoadGraph& graph,
                const std::vector<world::TrafficLight>& trafficLights,
                const std::vector<TrafficVehicle>& allTrafficVehicles,
                const vehicle::VehicleState& egoState,
                double egoLength,
                double egoWidth,
                bool v2vYield = false);

    [[nodiscard]] std::uint64_t id() const noexcept;
    [[nodiscard]] TrafficBehaviorState behaviorState() const noexcept;
    [[nodiscard]] const TrafficVehicleConfig& config() const noexcept;
    [[nodiscard]] const vehicle::VehicleState& state() const noexcept;
    [[nodiscard]] const std::vector<world::Vec2>& routeWaypoints() const noexcept;

private:
    static physics::BicycleParameters makeBicycleParams(const TrafficVehicleConfig& cfg) noexcept;

    void buildWaypoints(const world::RoadGraph& graph);
    [[nodiscard]] bool isNearIntersectionTurn() const noexcept;

    TrafficVehicleConfig config_;
    physics::KinematicBicycleModel model_;
    control::PurePursuitController purePursuit_;
    control::PIDController speedPid_;

    std::mt19937 rng_;
    double speedJitterFactor_{1.0};
    double greenReactionDelay_{0.2};
    double greenWaitTimer_{0.0};
    bool stoppedAtLight_{false};
    bool proceedMode_{false};
    bool routeCompleted_{false};

    vehicle::VehicleState state_{};
    TrafficBehaviorState behaviorState_{TrafficBehaviorState::FollowLane};
    std::vector<world::Vec2> waypoints_{};
};

} // namespace autosimx::traffic
