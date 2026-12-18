#pragma once

#include "autosimx/world/Vec2.hpp"

#include <cstdint>
#include <limits>
#include <string>

namespace autosimx::world {

/**
 * @brief Traffic signal aspect phases.
 */
enum class SignalPhase {
    Green,
    Yellow,
    Red
};

/**
 * @brief Configuration for a fixed-cycle intersection traffic light (SI units).
 */
struct TrafficLightConfig {
    std::uint64_t id{1};
    std::size_t intersectionNodeId{std::numeric_limits<std::size_t>::max()};
    Vec2 position{};            ///< Signal mast world position [m]
    Vec2 stopLinePosition{};    ///< Stop-line center position on approach lane [m]
    double approachHeading{0.0}; ///< Direction of traffic controlled by this signal [rad]
    double greenDuration{8.0};  ///< Green phase duration [s]
    double yellowDuration{2.0}; ///< Yellow phase duration [s]
    double redDuration{8.0};    ///< Red phase duration [s]
    SignalPhase initialPhase{SignalPhase::Red};
    double initialElapsed{0.0}; ///< Initial elapsed time in initialPhase [s]
    std::string label{};

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return greenDuration > 0.0 &&
               yellowDuration >= 0.0 &&
               redDuration > 0.0 &&
               initialElapsed >= 0.0;
    }
};

/**
 * @brief Deterministic fixed-timestep traffic signal state machine.
 */
class TrafficLight {
public:
    /**
     * @brief Constructs a traffic light with validated phase timings.
     * @throws std::invalid_argument if config.isValid() is false.
     */
    explicit TrafficLight(TrafficLightConfig config = {});

    /**
     * @brief Advances the signal clock by dt seconds and transitions phases.
     */
    void update(double dt) noexcept;

    /**
     * @brief Resets the signal to its initial phase and elapsed offset.
     */
    void reset() noexcept;

    [[nodiscard]] SignalPhase phase() const noexcept;
    [[nodiscard]] double timeInPhase() const noexcept;
    [[nodiscard]] double remainingPhaseTime() const noexcept;
    [[nodiscard]] bool isStopRequired() const noexcept;
    [[nodiscard]] const TrafficLightConfig& config() const noexcept;

private:
    [[nodiscard]] double durationFor(SignalPhase phase) const noexcept;
    [[nodiscard]] SignalPhase nextPhase(SignalPhase phase) const noexcept;

    TrafficLightConfig config_;
    SignalPhase phase_{SignalPhase::Red};
    double timeInPhase_{0.0};
};

} // namespace autosimx::world
