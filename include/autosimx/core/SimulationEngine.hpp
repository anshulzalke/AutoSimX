#pragma once

#include "autosimx/analytics/MetricsCollector.hpp"
#include "autosimx/control/PIDController.hpp"
#include "autosimx/control/PurePursuitController.hpp"
#include "autosimx/coordination/V2VCoordinator.hpp"
#include "autosimx/core/SimulationConfig.hpp"
#include "autosimx/perception/VirtualSensor.hpp"
#include "autosimx/physics/KinematicBicycleModel.hpp"
#include "autosimx/planning/AStarPlanner.hpp"
#include "autosimx/planning/DWAPlanner.hpp"
#include "autosimx/safety/CollisionDetector.hpp"
#include "autosimx/scenario/ScenarioDefinition.hpp"
#include "autosimx/traffic/TrafficVehicle.hpp"
#include "autosimx/vehicle/VehicleState.hpp"
#include "autosimx/world/Environment.hpp"
#include "autosimx/world/GeoCoordinate.hpp"
#include "autosimx/world/RoadGraph.hpp"
#include "autosimx/world/StaticObstacle.hpp"
#include "autosimx/world/TrafficLight.hpp"

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

namespace autosimx::core {

/**
 * @brief Autonomous route execution status.
 */
enum class TargetStatus {
    NoRoute,
    Driving,
    DestinationReached
};

/**
 * @brief Detailed planner and safety state exposed for telemetry and UI.
 */
enum class PlannerStatus {
    NoRoute,
    FollowingPath,
    AvoidingObstacle,
    SafeStop,
    EmergencyBrake,
    Collision,
    DestinationReached
};

/**
 * @brief Snapshot of a monitored ego vehicle, its curved trajectory, and status.
 */
struct MonitoredEgoInfo {
    std::size_t egoIndex{0};
    std::string label{};
    vehicle::VehicleState state{};
    std::vector<world::Vec2> trajectory{};
    std::vector<world::Vec2> assignedPath{};
    std::vector<world::Vec2> trailHistory{};
    PlannerStatus plannerStatus{PlannerStatus::NoRoute};
    coordination::V2VSignal v2vSignal{coordination::V2VSignal::Proceed};
    std::string yieldToId{};
};

/**
 * @brief Active perception/monitoring link from an ego vehicle to a detected traffic vehicle.
 */
struct MonitoringLink {
    std::size_t egoIndex{0};
    std::string egoLabel{};
    std::uint64_t targetTrafficId{0};
    std::string targetLabel{};
    world::Vec2 egoPosition{};
    world::Vec2 targetPosition{};
    double distance{0.0};
};

/**
 * @brief Deterministic, fixed-timestep simulation engine with zero UI dependencies.
 */
class SimulationEngine {
public:
    /**
     * @brief Constructs the engine with the given configuration and default road network.
     * @throws std::invalid_argument if config.isValid() is false.
     */
    explicit SimulationEngine(SimulationConfig config = {});

    /**
     * @brief Advances the simulation by a single fixed timestep if not paused.
     */
    void step();

    /**
     * @brief Accumulates elapsed wall-clock seconds and executes fixed-timestep updates.
     * @param elapsedSeconds Real-time delta since last call [s] (ignored if <= 0 or paused).
     */
    void advance(double elapsedSeconds);

    /**
     * @brief Sets the active driver actuation command (used in Manual mode).
     */
    void setControlCommand(const vehicle::ControlCommand& command) noexcept;

    /**
     * @brief Switches between Manual and Autonomous driving modes.
     */
    void setMode(Mode mode) noexcept;

    /**
     * @brief Enables or disables automatic emergency braking (AEB) override.
     */
    void setEmergencyBrakingEnabled(bool enabled) noexcept;

    /**
     * @brief Sets simulation playback speed multiplier clamped to [0.25, 4.0].
     */
    void setSpeedMultiplier(double multiplier) noexcept;

    /**
     * @brief Enables or disables continuous multi-trip autonomous looping.
     */
    void setContinuousLoop(bool enabled) noexcept;

    /**
     * @brief Clears structured event log entries in MetricsCollector.
     */
    void clearEventLog() noexcept;

    /**
     * @brief Replaces the active road network graph and clears any existing route/traffic.
     */
    void setRoadGraph(world::RoadGraph graph);

    /**
     * @brief Loads and initializes a validated ScenarioDefinition.
     */
    void loadScenario(const scenario::ScenarioDefinition& scenario);

    /**
     * @brief Clears any loaded scenario and restores clean default state.
     */
    void clearScenario() noexcept;

    /**
     * @brief Adds a static obstacle to the active road network.
     */
    std::uint64_t addStaticObstacle(const world::StaticObstacle& obstacle);

    /**
     * @brief Clears all static obstacles from the active road network.
     */
    void clearStaticObstacles() noexcept;

    /**
     * @brief Applies one of the built-in obstacle presets to the active road network.
     */
    void applyObstaclePreset(world::ObstaclePreset preset);

    /**
     * @brief Adds a traffic signal to the active road network.
     */
    std::uint64_t addTrafficLight(world::TrafficLightConfig lightConfig);

    /**
     * @brief Adds a deterministic traffic vehicle to the simulation.
     */
    void addTrafficVehicle(traffic::TrafficVehicleConfig vehicleConfig);

    /**
     * @brief Plans a global A* route from `start` to `goal`.
     */
    [[nodiscard]] planning::RouteResult planRoute(world::NodeId start,
                                                  world::NodeId goal,
                                                  bool placeVehicleAtStart = true);

    /**
     * @brief Updates terrain and weather modifiers for the active simulation.
     */
    void setEnvironment(const world::EnvironmentConditions& env) noexcept;
    void setTerrain(world::TerrainType terrain) noexcept;
    void setWeather(world::WeatherType weather) noexcept;

    /**
     * @brief Dynamically recalculates a route from the nearest graph node to `goal`.
     */
    [[nodiscard]] planning::RouteResult recalculateRoute(world::NodeId goal);

    void pause() noexcept;
    void resume() noexcept;
    void togglePause() noexcept;

    /**
     * @brief Resets simulation time, step count, safety counters, and reloads active scenario if set.
     */
    void reset() noexcept;

    [[nodiscard]] bool isPaused() const noexcept;
    [[nodiscard]] Mode mode() const noexcept;
    [[nodiscard]] TargetStatus targetStatus() const noexcept;
    [[nodiscard]] PlannerStatus plannerStatus() const noexcept;
    [[nodiscard]] double simulationTime() const noexcept;
    [[nodiscard]] std::uint64_t stepCount() const noexcept;
    [[nodiscard]] std::uint64_t emergencyBrakeCount() const noexcept;
    [[nodiscard]] std::uint64_t collisionCount() const noexcept;
    [[nodiscard]] std::uint64_t recalculationCount() const noexcept;
    [[nodiscard]] std::uint32_t scenarioSeed() const noexcept;
    [[nodiscard]] double speedMultiplier() const noexcept;
    [[nodiscard]] bool continuousLoop() const noexcept;
    [[nodiscard]] const SimulationConfig& config() const noexcept;
    [[nodiscard]] const world::EnvironmentConditions& environment() const noexcept;
    [[nodiscard]] const world::GeoCoordinateMapper& geoMapper() const noexcept;
    [[nodiscard]] const vehicle::VehicleState& vehicleState() const noexcept;
    [[nodiscard]] const vehicle::ControlCommand& controlCommand() const noexcept;
    [[nodiscard]] const world::RoadGraph& roadGraph() const noexcept;
    [[nodiscard]] const planning::RouteResult& activeRoute() const noexcept;
    [[nodiscard]] const perception::SensorScan& lastSensorScan() const noexcept;
    [[nodiscard]] const safety::SafetyAssessment& lastSafetyAssessment() const noexcept;
    [[nodiscard]] const std::vector<world::Vec2>& localTrajectory() const noexcept;
    [[nodiscard]] const std::vector<traffic::TrafficVehicle>& trafficVehicles() const noexcept;
    [[nodiscard]] const std::optional<scenario::ScenarioDefinition>& loadedScenario() const noexcept;
    [[nodiscard]] const analytics::MetricsCollector& metrics() const noexcept;
    [[nodiscard]] std::vector<MonitoredEgoInfo> monitoredEgos() const;
    [[nodiscard]] const std::vector<MonitoringLink>& monitoringLinks() const noexcept;
    [[nodiscard]] const std::vector<coordination::V2VBroadcastMessage>& v2vMessages() const noexcept;
    [[nodiscard]] std::optional<coordination::V2VBroadcastMessage> v2vMessageFor(const std::string& vehicleId) const;
    [[nodiscard]] std::size_t egoCount() const noexcept;
    [[nodiscard]] std::optional<world::Vec2> lookAheadPoint() const noexcept;
    [[nodiscard]] double distanceToGoal() const noexcept;
    [[nodiscard]] double crossTrackError() const noexcept;

private:
    static physics::BicycleParameters makeBicycleParameters(const SimulationConfig& config) noexcept;
    static control::PurePursuitConfig makePurePursuitConfig(const SimulationConfig& config) noexcept;
    static control::PIDConfig makePidConfig(const SimulationConfig& config) noexcept;
    static perception::VirtualSensorConfig makeSensorConfig(const SimulationConfig& config) noexcept;
    static planning::DWAConfig makeDwaConfig(const SimulationConfig& config) noexcept;
    static safety::SafetyConfig makeSafetyConfig(const SimulationConfig& config) noexcept;

    void applyScenarioInternal(const scenario::ScenarioDefinition& scenario);
    void updateV2VCoordination(double dt);
    void updateAutonomousControl(double dt);
    void updateSecondaryEgos(double dt);
    void updateTrailAndLinks();
    [[nodiscard]] bool replanContinuousRoute(const vehicle::VehicleState& state,
                                               std::mt19937& rng,
                                               std::vector<world::Vec2>& outWaypoints,
                                               std::string& outGoalName) const;
    [[nodiscard]] std::vector<world::Vec2> buildPredictedCurve(
        const vehicle::VehicleState& state,
        const std::vector<world::Vec2>& routeWaypoints,
        double cruiseSpeed) const;
    [[nodiscard]] world::Vec2 computeLocalGoalAlongRoute(double horizonMeters) const noexcept;
    [[nodiscard]] double computeTrafficLightSpeedCap() const noexcept;
    [[nodiscard]] double computeSignalSpeedCapFor(const vehicle::VehicleState& state) const noexcept;
    [[nodiscard]] std::vector<vehicle::VehicleState> collectTrafficStates() const;
    void refreshSensorScan();

    struct SecondaryEgoAgent {
        std::string label{"Ego-Blue"};
        vehicle::VehicleState state{};
        double cruiseSpeed{10.0};
        std::vector<world::Vec2> waypoints{};
        std::vector<world::Vec2> trailHistory{};
        std::vector<world::Vec2> predictedCurve{};
        control::PurePursuitController purePursuit;
        control::PIDController speedPid;
        PlannerStatus plannerStatus{PlannerStatus::FollowingPath};
        coordination::V2VSignal v2vSignal{coordination::V2VSignal::Proceed};
        std::string yieldToId{};
        std::mt19937 rng{43};
        bool destinationReached{false};
    };

    SimulationConfig config_;
    world::EnvironmentConditions environment_{world::EnvironmentConditions::from(world::TerrainType::NormalRoad, world::WeatherType::Clear)};
    world::GeoCoordinateMapper geoMapper_{};
    world::RoadGraph roadGraph_;
    physics::KinematicBicycleModel bicycleModel_;
    planning::AStarPlanner planner_{};
    control::PurePursuitController purePursuit_;
    control::PIDController speedPid_;
    perception::VirtualSensor virtualSensor_;
    planning::DWAPlanner dwaPlanner_;
    safety::CollisionDetector collisionDetector_;
    coordination::V2VCoordinator v2vCoordinator_{};
    analytics::MetricsCollector metrics_{};

    vehicle::VehicleState vehicleState_;
    vehicle::ControlCommand controlCommand_{};
    Mode mode_{Mode::Manual};
    TargetStatus targetStatus_{TargetStatus::NoRoute};
    PlannerStatus plannerStatus_{PlannerStatus::NoRoute};

    planning::RouteResult activeRoute_{};
    perception::SensorScan lastSensorScan_{};
    safety::SafetyAssessment lastSafetyAssessment_{};
    std::vector<world::Vec2> localTrajectory_{};
    std::vector<world::Vec2> primaryTrailHistory_{};
    std::vector<world::Vec2> primaryPredictedCurve_{};
    std::string primaryEgoLabel_{"Ego-Red"};
    std::vector<SecondaryEgoAgent> secondaryEgos_{};
    std::vector<MonitoringLink> monitoringLinks_{};
    std::vector<coordination::V2VBroadcastMessage> v2vMessages_{};
    std::unordered_map<std::string, coordination::V2VSignal> prevV2VSignals_{};
    std::mt19937 primaryContinuousRng_{42};
    double primarySafeStopTimer_{0.0};
    std::vector<traffic::TrafficVehicle> trafficVehicles_{};
    std::optional<world::Vec2> lookAheadPoint_{};
    std::optional<scenario::ScenarioDefinition> loadedScenario_{};

    double accumulator_{0.0};
    double simulationTime_{0.0};
    double speedMultiplier_{1.0};
    std::uint64_t stepCount_{0};
    std::uint64_t emergencyBrakeCount_{0};
    std::uint64_t collisionCount_{0};
    std::uint64_t recalculationCount_{0};
    std::uint32_t scenarioSeed_{42};
    bool wasEmergencyBraking_{false};
    bool inCollision_{false};
    bool hadObstacleDetection_{false};
    bool holdingAtRedLight_{false};
    bool paused_{false};
};

} // namespace autosimx::core
