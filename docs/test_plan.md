# AutoSimX Test Plan & Verification Checklist

## 1. Automated Test Suites (`tests/`)

All tests link `autosimx_core` and `GTest::gtest_main` (45 total tests across 14 executables):

| Test Executable | Focus & Coverage |
| --- | --- |
| `test_simulation_engine` | Initial defaults, config validation, forward acceleration, steering yaw, speed/steer clamping, pause/resume/reset |
| `test_bicycle_model` | Parameter validation, straight motion, analytical turning radius, forward/reverse/steering clamps |
| `test_astar_planner` | Shortest path selection, unreachable target rejection, `start == goal`, invalid node IDs |
| `test_controllers` | Pure Pursuit steering sign/clamping/empty-path safety; PID steady-state convergence & anti-windup |
| `test_autonomous_integration` | End-to-end A* + Pure Pursuit + PID navigation across straight, diagonal, and 90° intersection routes |
| `test_virtual_sensor` | Obstacle detection inside FOV/range, rejection outside FOV or beyond max range, traffic vehicle detection |
| `test_collision_detector` | SAT OBB overlap, exact disjoint OBB gap distance, rotated 45° edge cases |
| `test_dwa_planner` | Rejects colliding candidates, picks safe avoidance path around partial obstacle, returns `SafeStop` on blocked road |
| `test_safety_integration` | AEB stops before impact, partial blockage avoidance reaches goal, blocked road triggers `SafeStop`, collision recording with AEB off |
| `test_traffic_light` | Timing validation, `Green -> Yellow -> Red -> Green` phase cycling, `reset()` |
| `test_traffic_vehicle` | Stops at red light, proceeds on green, maintains safe following distance, bit-identical determinism with fixed seed |
| `test_scenario_loader` | Validates all 7 JSON scenarios; rejects missing files, malformed JSON, missing fields, invalid nodes, negative parameters |
| `test_traffic_integration` | Signalized intersection navigation, `05_blocked_road.json` `SafeStop`, `07_multiple_vehicles.json` deterministic reset |
| `test_metrics_collector` | Travel distance integration, avg/max speed & CTE, safety counters, valid CSV export, invalid-path error handling |

---

## 2. Determinism & Reproducibility Strategy

1. **Fixed Timestep:** Simulation physics and agents advance in exact `0.02 s` increments (`simulationTime = stepCount * timeStep`) without floating-point accumulation drift.
2. **Seeded Traffic Agents:** Each `TrafficVehicle` owns a dedicated `std::mt19937` seeded from the scenario's fixed `seed`. Calling `SimulationEngine::reset()` re-applies the active `ScenarioDefinition` and re-seeds every RNG, producing identical trajectories.
3. **Deterministic Local Planning:** `DWAPlanner` evaluates a fixed `(6 x 17)` grid with no random sampling.

---

## 3. Demo Recording & Screenshot Checklist (All 7 Scenarios)

Run `./build/AutoSimX`, load each scenario from the **Scenarios** panel, and verify/capture the following:

- [ ] **01 - Basic Road Driving (`01_basic_road_driving.json`)**
  - Verify cyan A* path from `N0` to `N7`, smooth turn at `N1` & `N6`, `REACHED` badge, and Speed/CTE chart update.
- [ ] **02 - Obstacle Avoidance (`02_obstacle_avoidance.json`)**
  - Capture screenshot showing orange simulated FOV ray hits on the parked van, lime dashed DWA avoidance trajectory, and `AVOIDING OBSTACLE` status.
- [ ] **03 - Moving Traffic (`03_moving_traffic.json`)**
  - Verify ego catches up to amber `Lead Sedan` (`V1:LANE`) without colliding and reaches `N3`.
- [ ] **04 - Traffic Signal Intersection (`04_traffic_signal_intersection.json`)**
  - Capture screenshot of ego waiting behind the Red stop line while `Cross-Traffic Coupe` passes through `N1`, then proceeding on Green.
- [ ] **05 - Blocked Road (`05_blocked_road.json`)**
  - Verify `SAFE STOP` status badge, event log warning (`No safe trajectory available — SafeStop engaged`), and `Col: 0`.
- [ ] **06 - Emergency Stop (`06_emergency_stop.json`)**
  - Verify immediate `EMERGENCY BRAKE` activation (`AEB: 1`), `v = 0.00 m/s` before obstruction, and `CRIT` event in Event Log.
- [ ] **07 - Multiple Vehicles (`07_multiple_vehicles.json`)**
  - Verify 3 circulating traffic vehicles (`LANE`, `TURN`, `RED`, `GAP`), signal cycling at `N2`, work zone avoidance, and click **Export CSV Report...** to inspect the exported CSV.
