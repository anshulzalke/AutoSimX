#include "autosimx/world/TrafficLight.hpp"

#include <gtest/gtest.h>

#include <stdexcept>

namespace {

using autosimx::world::SignalPhase;
using autosimx::world::TrafficLight;
using autosimx::world::TrafficLightConfig;

TEST(TrafficLightTest, RejectsInvalidDurations) {
    TrafficLightConfig badGreen;
    badGreen.greenDuration = 0.0;
    EXPECT_THROW(TrafficLight{badGreen}, std::invalid_argument);

    TrafficLightConfig badRed;
    badRed.redDuration = -1.0;
    EXPECT_THROW(TrafficLight{badRed}, std::invalid_argument);
}

TEST(TrafficLightTest, CyclesThroughGreenYellowRedAndResets) {
    TrafficLightConfig cfg;
    cfg.greenDuration = 6.0;
    cfg.yellowDuration = 2.0;
    cfg.redDuration = 5.0;
    cfg.initialPhase = SignalPhase::Green;
    cfg.initialElapsed = 0.0;

    TrafficLight light(cfg);
    EXPECT_EQ(light.phase(), SignalPhase::Green);
    EXPECT_FALSE(light.isStopRequired());

    light.update(5.5);
    EXPECT_EQ(light.phase(), SignalPhase::Green);
    EXPECT_NEAR(light.remainingPhaseTime(), 0.5, 1e-9);

    light.update(1.0); // total 6.5 s -> Yellow (0.5 s elapsed)
    EXPECT_EQ(light.phase(), SignalPhase::Yellow);
    EXPECT_TRUE(light.isStopRequired());

    light.update(2.0); // total 8.5 s -> Red (0.5 s elapsed)
    EXPECT_EQ(light.phase(), SignalPhase::Red);
    EXPECT_TRUE(light.isStopRequired());

    light.update(5.0); // total 13.5 s -> wraps back to Green
    EXPECT_EQ(light.phase(), SignalPhase::Green);

    light.reset();
    EXPECT_EQ(light.phase(), SignalPhase::Green);
    EXPECT_DOUBLE_EQ(light.timeInPhase(), 0.0);
}

} // namespace
