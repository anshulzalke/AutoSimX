#include "autosimx/traffic/TrafficVehicle.hpp"
#include "autosimx/world/RoadGraph.hpp"
#include "autosimx/world/TrafficLight.hpp"

#include <gtest/gtest.h>

#include <vector>

namespace {

using autosimx::traffic::TrafficBehaviorState;
using autosimx::traffic::TrafficVehicle;
using autosimx::traffic::TrafficVehicleConfig;
using autosimx::vehicle::VehicleState;
using autosimx::world::RoadGraph;
using autosimx::world::SignalPhase;
using autosimx::world::TrafficLight;
using autosimx::world::TrafficLightConfig;
using autosimx::world::Vec2;

TEST(TrafficVehicleTest, StopsAtRedLightAndProceedsOnGreen) {
    RoadGraph graph = RoadGraph::createDefaultNetwork();

    TrafficLightConfig lightCfg;
    lightCfg.position = Vec2{-5.5, -6.0};
    lightCfg.stopLinePosition = Vec2{-5.5, 0.0};
    lightCfg.approachHeading = 0.0;
    lightCfg.greenDuration = 8.0;
    lightCfg.yellowDuration = 2.0;
    lightCfg.redDuration = 4.0;
    lightCfg.initialPhase = SignalPhase::Red;

    std::vector<TrafficLight> lights{TrafficLight(lightCfg)};

    TrafficVehicleConfig tvCfg;
    tvCfg.id = 1;
    tvCfg.routeNodes = {0, 1, 2}; // (-60,0) -> (0,0) -> (60,0)
    tvCfg.loopRoute = false;
    tvCfg.desiredSpeed = 8.0;
    tvCfg.seed = 42;
    tvCfg.initialState = VehicleState{.x = -25.0, .y = 0.0, .heading = 0.0, .speed = 6.0};

    TrafficVehicle tv(tvCfg, graph);
    const std::vector<TrafficVehicle> emptyOthers;
    const VehicleState farEgo{.x = -200.0, .y = -200.0};

    // Run 4.0 s during Red phase
    bool sawRedStop = false;
    for (int i = 0; i < 200; ++i) {
        lights[0].update(0.02);
        tv.update(0.02, graph, lights, emptyOthers, farEgo, 4.5, 1.9);
        if (tv.behaviorState() == TrafficBehaviorState::StopAtRedLight) {
            sawRedStop = true;
        }
    }

    EXPECT_TRUE(sawRedStop);
    EXPECT_LT(tv.state().x, lightCfg.stopLinePosition.x);
    EXPECT_LE(tv.state().speed, 0.5);

    // Light switches to Green at t = 4.0 s; run another 4.0 s
    bool sawProceed = false;
    for (int i = 0; i < 200; ++i) {
        lights[0].update(0.02);
        tv.update(0.02, graph, lights, emptyOthers, farEgo, 4.5, 1.9);
        if (tv.behaviorState() == TrafficBehaviorState::ProceedAtGreenLight) {
            sawProceed = true;
        }
    }

    EXPECT_TRUE(sawProceed);
    EXPECT_GT(tv.state().x, lightCfg.stopLinePosition.x + 2.0);
    EXPECT_GT(tv.state().speed, 3.0);
}

TEST(TrafficVehicleTest, MaintainsSafeFollowingDistanceAndIsDeterministic) {
    RoadGraph graph = RoadGraph::createDefaultNetwork();

    TrafficVehicleConfig cfg;
    cfg.id = 1;
    cfg.routeNodes = {0, 1, 2, 3};
    cfg.loopRoute = false;
    cfg.desiredSpeed = 10.0;
    cfg.seed = 777;
    cfg.initialState = VehicleState{.x = -40.0, .y = 0.0, .heading = 0.0, .speed = 8.0};

    const VehicleState stoppedLeadEgo{.x = -12.0, .y = 0.0, .heading = 0.0, .speed = 0.0};
    const std::vector<TrafficLight> noLights;
    const std::vector<TrafficVehicle> emptyOthers;

    TrafficVehicle tvA(cfg, graph);
    TrafficVehicle tvB(cfg, graph);

    bool sawFollowDistance = false;
    for (int i = 0; i < 250; ++i) {
        tvA.update(0.02, graph, noLights, emptyOthers, stoppedLeadEgo, 4.5, 1.9);
        tvB.update(0.02, graph, noLights, emptyOthers, stoppedLeadEgo, 4.5, 1.9);

        // Bit-identical determinism across identically seeded runs
        EXPECT_DOUBLE_EQ(tvA.state().x, tvB.state().x);
        EXPECT_DOUBLE_EQ(tvA.state().y, tvB.state().y);
        EXPECT_DOUBLE_EQ(tvA.state().speed, tvB.state().speed);

        if (tvA.behaviorState() == TrafficBehaviorState::MaintainSafeDistance) {
            sawFollowDistance = true;
        }
    }

    EXPECT_TRUE(sawFollowDistance);
    // Must stop safely behind stopped lead vehicle at x = -12 m
    EXPECT_LT(tvA.state().x, stoppedLeadEgo.x - 4.5);
    EXPECT_NEAR(tvA.state().speed, 0.0, 0.1);
}

} // namespace
