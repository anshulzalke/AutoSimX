#include "autosimx/world/TrafficLight.hpp"

#include <algorithm>
#include <stdexcept>

namespace autosimx::world {

TrafficLight::TrafficLight(TrafficLightConfig config)
    : config_(std::move(config)) {
    if (!config_.isValid()) {
        throw std::invalid_argument("TrafficLightConfig contains invalid phase durations.");
    }
    reset();
}

void TrafficLight::update(double dt) noexcept {
    if (dt <= 0.0) {
        return;
    }

    timeInPhase_ += dt;
    while (true) {
        const double dur = durationFor(phase_);
        if (dur <= 0.0) {
            phase_ = nextPhase(phase_);
            continue;
        }
        if (timeInPhase_ + 1e-12 < dur) {
            break;
        }
        timeInPhase_ = std::max(0.0, timeInPhase_ - dur);
        phase_ = nextPhase(phase_);
    }
}

void TrafficLight::reset() noexcept {
    phase_ = config_.initialPhase;
    timeInPhase_ = 0.0;
    if (config_.initialElapsed > 0.0) {
        update(config_.initialElapsed);
    }
}

SignalPhase TrafficLight::phase() const noexcept {
    return phase_;
}

double TrafficLight::timeInPhase() const noexcept {
    return timeInPhase_;
}

double TrafficLight::remainingPhaseTime() const noexcept {
    return std::max(0.0, durationFor(phase_) - timeInPhase_);
}

bool TrafficLight::isStopRequired() const noexcept {
    return phase_ == SignalPhase::Red || phase_ == SignalPhase::Yellow;
}

const TrafficLightConfig& TrafficLight::config() const noexcept {
    return config_;
}

double TrafficLight::durationFor(SignalPhase phase) const noexcept {
    switch (phase) {
    case SignalPhase::Green:
        return config_.greenDuration;
    case SignalPhase::Yellow:
        return config_.yellowDuration;
    case SignalPhase::Red:
        return config_.redDuration;
    }
    return config_.redDuration;
}

SignalPhase TrafficLight::nextPhase(SignalPhase phase) const noexcept {
    switch (phase) {
    case SignalPhase::Green:
        return config_.yellowDuration > 0.0 ? SignalPhase::Yellow : SignalPhase::Red;
    case SignalPhase::Yellow:
        return SignalPhase::Red;
    case SignalPhase::Red:
        return SignalPhase::Green;
    }
    return SignalPhase::Green;
}

} // namespace autosimx::world
