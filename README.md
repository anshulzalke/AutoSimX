# AutoSimX

**AutoSimX** is a software-only, deterministic autonomous vehicle & agricultural simulation platform built in **C++20** with a **Qt6 Widgets** desktop GUI, a **C++20 REST/WebSocket backend**, a **React + TypeScript + Three.js** 3D web workspace, and an optional non-blocking **Python FastAPI + Scikit-Learn AI service** on macOS (Apple Silicon).

> **Disclaimer:** AutoSimX is a software-only simulation and educational/research engineering tool. All perception readings (`VirtualSensor`), vehicle physics (`KinematicBicycleModel`), and safety overrides (`CollisionDetector` / AEB) are deterministic software models in a simulated world. AutoSimX makes no real-world safety, hardware-in-the-loop, or certification claims.

---

## Screenshots

### 3D Agricultural Field & Tractor Integration
![3D Agricultural Field & Tractor Integration](docs/screenshots/3D%20integration.png)

### Live Simulation & Telemetry Demo
![Live Simulation & Telemetry Demo](docs/screenshots/Live%20Demo.png)

### Algorithm Benchmarks (A* vs Dijkstra vs DWA)
![Algorithm Benchmarks (A* vs Dijkstra vs DWA)](docs/screenshots/Algorithm%20Benchmark.png)

### City / Road Intersection Mode
![City / Road Intersection Mode](docs/screenshots/For%20City.png)

---

## Core Features

- **Strict Core/UI Separation:** `autosimx_core` is plain C++20 with zero Qt dependencies, operating exclusively in SI units (`m`, `s`, `rad`, `m/s`, `m/s²`) on a deterministic `0.02 s` (`50 Hz`) fixed timestep.
- **Multithreaded C++20 Orchestration:** `MultithreadedRunner` separates **Physics**, **Navigation**, **Obstacle Processing**, **Telemetry** (~15 Hz), and **Event Processing** using `std::thread`, `std::mutex`, `std::atomic`, and `std::condition_variable`.
- **Global & Local Autonomous Navigation:**
  - `AStarPlanner` and `DijkstraPlanner` compute shortest directed paths over a multi-intersection `RoadGraph`, instrumented with exact node expansions and runtime (µs).
  - `PurePursuitController` + anti-windup `PIDController` track the global path with speed profiling for turns and final stops.
  - `DWAPlanner` (Dynamic Window Approach) predicts kinematic bicycle rollouts over a `2.4 s` horizon, rejects colliding or off-corridor trajectories, avoids partial obstacles, and enters explicit `SafeStop` on blocked roads.
- **Environment, Terrain, GPS & Agricultural Autonomy:**
  - `Environment` supports `NormalRoad`, `RoughTerrain`, `AgriculturalField`, and `LowVisibility` with `Clear`, `Rain`, `Fog`, and `Night` weather modifiers (visibility, friction, rolling resistance, fuel rate, speed cap).
  - `GeoCoordinate` provides local ENU ↔ WGS84 GPS coordinate mapping and boustrophedon agricultural field swath waypoint generation.
- **Simulated Perception & Active Safety:**
  - `VirtualSensor` simulates a configurable 2D FOV (`120°`, `61` rays, `35 m` range) using exact ray-OBB intersections.
  - `CollisionDetector` uses Separating Axis Theorem (SAT) OBB checks, exact OBB-to-OBB clearance, and dynamic forward-corridor Automatic Emergency Braking (AEB).
  - Typed obstacles (`Vehicle`, `Tree`, `Rock`, `Pedestrian`, `Roadblock`) support emergency braking and dynamic route recalculation.
- **Deterministic Traffic & Validated JSON Scenarios:**
  - `TrafficLight` (`Green` / `Yellow` / `Red`) and `TrafficVehicle` finite state machines (`FollowLane`, `MaintainSafeDistance`, `StopAtRedLight`, `ProceedAtGreenLight`, `TurnAtIntersection`) driven by fixed `std::mt19937` seeds.
  - `ScenarioLoader` validates JSON scenario files via `nlohmann/json` without silent fallbacks.
- **Live Engineering Dashboards, Backend & AI Layer:**
  - `MetricsCollector` records real travel distance, average/max speed, cross-track error, A* & step execution timings, structured event logs, and CSV export.
  - **C++20 Backend (`backend/`):** REST + WebSocket (`WS /ws/telemetry` at ~15 Hz) server exposing simulation control, live obstacles/vehicles, environment switching, dashboard stats, and live A\*/Dijkstra/DWA benchmarks, with PostgreSQL schema (`backend/db/schema.sql`).
  - **3D Web UI (`frontend/`):** React + TypeScript + Tailwind CSS + Three.js daylight PBR workspace with Agricultural Field & City/Road modes, 2D live minimap, live entity table, algorithm benchmarks view, and AI Copilot panel.
  - **Non-Blocking AI Service (`ai_service/`):** FastAPI + Scikit-Learn microservice for obstacle classification, predictive TTC collision risk estimation, terrain classification, route cost weighting, speed optimization, autonomous decision engine, and natural-language explanations (`POST /api/ai/explain`).
  - **Qt6 Desktop GUI:** Optional dockable desktop dashboard with `ControlPanel`, `ScenarioPanel`, `SimulationView`, `Simulation3DView`, `TelemetryPanel`, `AnalyticsPanel` (live `QPainter` Speed & CTE charts), and `EventLogPanel`.

---

## Module Architecture

```
AutoSimX
├── include/autosimx/ & src/
│   ├── core/          SimulationEngine, SimulationConfig, MultithreadedRunner
│   ├── world/         RoadGraph, StaticObstacle, TrafficLight, Environment, GeoCoordinate, Vec2
│   ├── vehicle/       VehicleState, ControlCommand (fuel, battery, engine temp, distance)
│   ├── physics/       KinematicBicycleModel, BicycleParameters
│   ├── planning/      AStarPlanner, DijkstraPlanner, DWAPlanner (local + SafeStop)
│   ├── control/       PurePursuitController, PIDController (anti-windup)
│   ├── perception/    VirtualSensor (simulated ray-OBB FOV scanner)
│   ├── safety/        CollisionDetector (SAT OBB + AEB)
│   ├── traffic/       TrafficVehicle (seeded deterministic FSM)
│   ├── coordination/  V2VCoordinator
│   ├── scenario/      ScenarioLoader, ScenarioDefinition (nlohmann/json)
│   ├── analytics/     MetricsCollector, AIStateExporter, EventLogEntry, CSV/JSON export
│   └── ui/            MainWindow, SimulationView, Simulation3DView, ControlPanel,
│                      ScenarioPanel, TelemetryPanel, AnalyticsPanel, EventLogPanel
├── backend/           C++20 REST + WebSocket server & PostgreSQL schema (backend/db/schema.sql)
├── frontend/          React + TypeScript + Tailwind CSS + Three.js 3D workspace
├── ai_service/        Python FastAPI + Scikit-Learn non-blocking AI layer
├── assets/scenarios/  11 repeatable JSON scenarios (01–11)
├── tests/             GoogleTest unit & integration suites
├── benchmarks/        A* vs. Dijkstra vs. DWA & fixed-timestep loop benchmarks
└── docs/              architecture.md, algorithms.md, test_plan.md, screenshots/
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
8. `08_3d_intersection_monitor.json` — 4-way signalized intersection with `Ego-Red`, `Ego-Blue`, 5 traffic vehicles, V2V coordination, and continuous looping.
9. `09_rough_terrain.json` — Autonomous haul vehicle navigating rough terrain with rocks and fallen trees under elevated rolling resistance.
10. `10_low_visibility.json` — Reduced-visibility fog crossing with speed cap and emergency braking active.
11. `11_agricultural_field.json` — Autonomous tractor executing parallel boustrophedon field swath passes with typed field obstacles.

---

## Measured Benchmark Snapshot (macOS Apple Silicon, Default Ninja Build)

| Benchmark | Measured Result |
| --- | --- |
| `AStarPlanner` (25 nodes, 500 runs) | Avg `0.0171 ms` \| P95 `0.0191 ms` |
| `AStarPlanner` (100 nodes, 300 runs) | Avg `0.0296 ms` \| P95 `0.0573 ms` |
| `AStarPlanner` (400 nodes, 150 runs) | Avg `0.1174 ms` \| P95 `0.1523 ms` |
| `SimulationEngine::step()` (5,000 ticks, 3 traffic vehicles, 1 obstacle) | Avg `0.1523 ms` \| P95 `1.0508 ms` \| `6564.2 Hz` |
