#pragma once

#include "autosimx/vehicle/VehicleState.hpp"
#include "autosimx/world/Vec2.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace autosimx::coordination {

/**
 * @brief Intended maneuver at an upcoming intersection.
 */
enum class TurnIntent {
    Straight,
    Left,
    Right
};

/**
 * @brief Broadcasted V2V coordination decision signal.
 */
enum class V2VSignal {
    Proceed,
    Yielding,
    Stopping,
    Turning,
    ChangingPath
};

/**
 * @brief Simulated in-memory V2V broadcast state for one vehicle.
 */
struct V2VBroadcastMessage {
    std::string vehicleId{};
    bool isEgo{false};
    std::size_t egoIndex{0};
    std::uint64_t trafficId{0};

    world::Vec2 position{};
    double speed{0.0};
    double heading{0.0};

    TurnIntent intendedTurn{TurnIntent::Straight};
    double etaToIntersectionSeconds{99.0};
    int priority{1};

    V2VSignal signal{V2VSignal::Proceed};
    std::string yieldToId{};
    std::string reason{};
    std::vector<world::Vec2> predictedPath{};
};

/**
 * @brief Input snapshot submitted by each vehicle agent to V2VCoordinator.
 */
struct V2VAgentInput {
    std::string vehicleId{};
    bool isEgo{false};
    std::size_t egoIndex{0};
    std::uint64_t trafficId{0};
    vehicle::VehicleState state{};
    std::vector<world::Vec2> path{};
    int basePriority{1};
    bool isChangingPath{false};
    bool isForcedStop{false};
};

/**
 * @brief Configuration for V2V intersection conflict prediction and negotiation.
 */
struct V2VConfig {
    world::Vec2 intersectionCenter{0.0, 0.0};
    double conflictRadius{6.2};        ///< Half-extent of intersection conflict zone [m]
    double conflictTimeWindow{3.5};    ///< Look-ahead conflict window [s]
    double etaTieMargin{0.4};          ///< ETA tie threshold for priority tie-break [s]
    double minSafeSeparation{4.8};     ///< Predicted trajectory overlap threshold [m]
    double maxYieldWaitSeconds{4.0};   ///< Anti-deadlock timeout [s]
};

/**
 * @brief Deterministic in-memory V2V intersection coordination & decision engine.
 */
class V2VCoordinator {
public:
    explicit V2VCoordinator(V2VConfig config = {});

    void reset() noexcept;

    /**
     * @brief Evaluates conflict predictions, resolves right-of-way, and emits V2V messages.
     */
    [[nodiscard]] std::vector<V2VBroadcastMessage> evaluate(
        const std::vector<V2VAgentInput>& agents,
        double dt);

    [[nodiscard]] const std::vector<V2VBroadcastMessage>& lastMessages() const noexcept;
    [[nodiscard]] static std::string signalToString(V2VSignal signal);
    [[nodiscard]] static std::string turnToString(TurnIntent turn);

private:
    [[nodiscard]] TurnIntent classifyTurn(const vehicle::VehicleState& state,
                                          const std::vector<world::Vec2>& path) const noexcept;
    [[nodiscard]] double computeEtaToConflict(const vehicle::VehicleState& state) const noexcept;
    [[nodiscard]] std::vector<world::Vec2> sampleForwardPath(const vehicle::VehicleState& state,
                                                             const std::vector<world::Vec2>& path) const;
    [[nodiscard]] bool pathsConflict(const std::vector<world::Vec2>& pathA,
                                     double headingA,
                                     const std::vector<world::Vec2>& pathB,
                                     double headingB) const noexcept;

    V2VConfig config_;
    std::vector<V2VBroadcastMessage> lastMessages_{};
    std::unordered_map<std::string, double> yieldTimers_{};
    std::unordered_map<std::string, double> releaseGraceTimers_{};
};

} // namespace autosimx::coordination
