# AutoSimX

**AutoSimX** is a software-only, deterministic 2D autonomous vehicle simulator built in **C++20** with a **Qt6 Widgets** engineering dashboard on macOS (Apple Silicon).

> **Disclaimer:** AutoSimX is a software-only simulation and educational/research engineering tool. All perception readings (`VirtualSensor`), vehicle physics (`KinematicBicycleModel`), and safety overrides (`CollisionDetector` / AEB) are deterministic software models in a 2D world. AutoSimX makes no real-world safety, hardware-in-the-loop, or certification claims.

---

## Core Features

- **Strict Core/UI Separation:** `autosimx_core` is plain C++20 with zero Qt dependencies, operating exclusively in SI units (`m`, `s`, `rad`, `m/s`, `m/s²`) on a deterministic `0.02 s` (`50 Hz`) fixed timestep.
- **Global & Local Autonomous Navigation:**
  - `AStarPlanner` computes shortest directed paths over a multi-intersection `RoadGraph`.
  - `PurePursuitController` + anti-windup `PIDController` track the global path with speed profiling for turns and final stops.
  - `DWAPlanner` (Dynamic Window Approach) predicts kinematic bicycle rollouts over a `2.4 s` horizon, rejects colliding or off-corridor trajectories, avoids partial obstacles, and enters explicit `SafeStop` on blocked roads.
- **Simulated Perception & Active Safety:**
  - `VirtualSensor` simulates a configurable 2D FOV (`120°`, `61` rays, `35 m` range) using exact ray-OBB intersections.
  - `CollisionDetector` uses Separating Axis Theorem (SAT) OBB checks, exact OBB-to-OBB clearance, and dynamic forward-corridor Automatic Emergency Braking (AEB).
- **Deterministic Traffic & Validated JSON Scenarios:**
  - `TrafficLight` (`Green` / `Yellow` / `Red`) and `TrafficVehicle` finite state machines (`FollowLane`, `MaintainSafeDistance`, `StopAtRedLight`, `ProceedAtGreenLight`, `TurnAtIntersection`) driven by fixed `std::mt19937` seeds.
  - `ScenarioLoader` validates JSON scenario files via `nlohmann/json` without silent fallbacks.
- **Live Engineering Dashboard & Analytics:**
  - `MetricsCollector` records real travel distance, average/max speed, cross-track error, A* & step execution timings, structured event logs, and CSV export.
  - Qt6 dockable dashboard with `ControlPanel`, `ScenarioPanel`, `SimulationView`, `TelemetryPanel`, `AnalyticsPanel` (live `QPainter` Speed & CTE charts), and `EventLogPanel`.

---

## Module Architecture

```
AutoSimX
├── include/autosimx/ & src/
│   ├── core/        SimulationEngine, SimulationConfig (50 Hz fixed timestep)
│   ├── world/       RoadGraph, StaticObstacle, TrafficLight, Vec2
│   ├── vehicle/     VehicleState, ControlCommand
│   ├── physics/     KinematicBicycleModel, BicycleParameters
│   ├── planning/    AStarPlanner (global), DWAPlanner (local + SafeStop)
│   ├── control/     PurePursuitController, PIDController (anti-windup)
│   ├── perception/  VirtualSensor (simulated ray-OBB FOV scanner)
│   ├── safety/      CollisionDetector (SAT OBB + AEB)
│   ├── traffic/     TrafficVehicle (seeded deterministic FSM)
│   ├── scenario/    ScenarioLoader, ScenarioDefinition (nlohmann/json)
│   ├── analytics/   MetricsCollector, EventLogEntry, CSV export
│   └── ui/          MainWindow, SimulationView, ControlPanel, ScenarioPanel,
│                    TelemetryPanel, AnalyticsPanel, EventLogPanel
├── assets/scenarios/  7 repeatable JSON scenarios
├── tests/             14 GoogleTest suites (45 test cases)
├── benchmarks/        A* & fixed-timestep loop benchmarks
└── docs/              architecture.md, algorithms.md, test_plan.md
```

---

## Prerequisites & Build (macOS Apple Silicon / M3)

Install dependencies via Homebrew:

```zsh
brew install cmake ninja qt@6 googletest nlohmann-json
```

Configure, build, and run all tests:

```zsh
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6)"
cmake --build build
ctest --test-dir build --output-on-failure
```

Launch the desktop simulator:

```zsh
./build/AutoSimX
```

Run performance benchmarks:

```zsh
./build/autosimx_benchmarks
```

---

## Controls & Keyboard Shortcuts

| Input | Action |
| --- | --- |
| `W` / `Up` | Accelerate forward (Manual mode) |
| `S` / `Down` | Reverse / decelerate (Manual mode) |
| `A` / `Left` | Steer left (Manual mode) |
| `D` / `Right` | Steer right (Manual mode) |
| `Space` | Brake (Manual mode) |
| `P` | Pause / Resume simulation |
| `R` | Reset simulation (or reload active scenario with original seed) |
| Mouse Scroll | Zoom camera in / out |

---

## Included Scenarios (`assets/scenarios/`)

1. `01_basic_road_driving.json` — Clear multi-intersection autonomous navigation (`N0` -> `N7`).
2. `02_obstacle_avoidance.json` — Partial lane obstructions avoided via DWA local planning.
3. `03_moving_traffic.json` — Ego navigates behind a slower seeded traffic vehicle.
4. `04_traffic_signal_intersection.json` — Ego stops at a Red signal before `N1` while cross-traffic moves, then proceeds on Green.
5. `05_blocked_road.json` — Full road barricade triggering explicit `SafeStop` with zero collision.
6. `06_emergency_stop.json` — High-speed close obstruction triggering Automatic Emergency Braking (AEB).
7. `07_multiple_vehicles.json` — Multi-agent urban traffic with 3 circulating vehicles, traffic light, and static work zone.

---

## Measured Benchmark Snapshot (macOS Apple Silicon, Default Ninja Build)

| Benchmark | Measured Result |
| --- | --- |
| `AStarPlanner` (25 nodes, 500 runs) | Avg `0.0171 ms` \| P95 `0.0191 ms` |
| `AStarPlanner` (100 nodes, 300 runs) | Avg `0.0296 ms` \| P95 `0.0573 ms` |
| `AStarPlanner` (400 nodes, 150 runs) | Avg `0.1174 ms` \| P95 `0.1523 ms` |
| `SimulationEngine::step()` (5,000 ticks, 3 traffic vehicles, 1 obstacle) | Avg `0.1523 ms` \| P95 `1.0508 ms` \| `6564.2 Hz` |

---

## Screenshots & Demo Recording

> *Place captured screenshots / GIFs under `docs/media/` following the checklist in [docs/test_plan.md](docs/test_plan.md).*
>
> - `docs/media/01_dashboard_overview.png` — Full Qt6 engineering dashboard during autonomous navigation
> - `docs/media/02_dwa_avoidance.png` — DWA lime trajectory bypassing a partial road obstruction
> - `docs/media/03_traffic_intersection.png` — Traffic lights & multi-vehicle intersection flow
## Screenshots

### 3D Multi-Vehicle Intersection & Monitoring View
![AutoSimX 3D Intersection Monitor](docs/screenshots/3d_intersection_monitor.png)

### Dashboard Overview & Live Telemetry
![AutoSimX Dashboard Overview](docs/screenshots/dashboard_overview.png)

## Screenshots

### 3D Multi-Vehicle Intersection (sc1)
![AutoSimX 3D View 1](docs/screenshots/sc1.png)

### 2D Top-Down View & Dashboard (sc2)
![AutoSimX 2D View](docs/screenshots/sc2.png)

### 3D Intersection & Live Monitoring (sc3)
![AutoSimX 3D View 2](docs/screenshots/sc3.png)
