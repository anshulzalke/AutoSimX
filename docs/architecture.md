# AutoSimX Architecture

## 1. Core vs. UI Boundary

AutoSimX enforces a strict compile-time and dependency boundary between simulation logic and presentation:

- **`autosimx_core` (Static Library):**
  - Compiled purely in standard **C++20** plus `nlohmann_json::nlohmann_json`.
  - Contains **zero Qt headers or symbols** (`include/`, `src/core/`, `src/world/`, `src/physics/`, `src/planning/`, `src/control/`, `src/perception/`, `src/safety/`, `src/traffic/`, `src/scenario/`, `src/analytics/`).
  - Headless unit tests, integration tests, and benchmarks link directly against `autosimx_core` without initializing `QApplication`.
- **`AutoSimX` (Qt6 Widgets Desktop Application):**
  - Links `autosimx_core` and `Qt6::Widgets`.
  - Uses a `16 ms` (~60 Hz) `QTimer` + `QElapsedTimer` to feed wall-clock elapsed seconds (scaled by `[0.25x, 4.00x]`) into `SimulationEngine::advance()`, while refreshing `TelemetryPanel`, `AnalyticsPanel`, and `EventLogPanel` at ~12.5 Hz.

---

## 2. Fixed-Timestep Simulation Loop

Every fixed step (`dt = 0.02 s` / `50 Hz` by default) inside `SimulationEngine::step()` executes deterministically in the following order:

```
ScenarioDefinition (optional JSON)
        │
        ▼
[1] World & Traffic Update
    ├── TrafficLight::update(dt)        (Green -> Yellow -> Red -> Green)
    └── TrafficVehicle::update(dt, ...) (Seeded FSM + Bicycle Model)
        │
        ▼
[2] Simulated Perception
    └── VirtualSensor::scan(...)        (Ray-OBB intersections over obstacles + traffic)
        │
        ▼
[3] Planning & Control (Autonomous Mode)
    ├── Check TrafficLight stop lines ahead
    ├── Obstacle within dwaActivationDistance (22 m)?
    │     ├── No  -> PurePursuitController + PIDController (FollowingPath)
    │     └── Yes -> DWAPlanner::plan(...)
    │                  ├── Safe trajectory found -> AvoidingObstacle
    │                  └── Zero safe candidates  -> SafeStop (full brake)
        │
        ▼
[4] Active Safety & Collision Boundary
    ├── CollisionDetector::evaluate(...) (Forward corridor AEB override)
    └── KinematicBicycleModel::step(...) + SAT OBB penetration guard
        │
        ▼
[5] Analytics & UI Snapshot
    └── MetricsCollector::recordStep(...) -> TelemetryPanel / AnalyticsPanel / EventLogPanel
```

---

## 3. Coordinate Frame & SI Units

| Quantity | Unit | Convention |
| --- | --- | --- |
| Position `(x, y)` | `m` | Right-handed 2D world frame: `+X` East/Right, `+Y` North/Up |
| Heading / Yaw (`heading`) | `rad` | Wrapped to $[-\pi, \pi]$, `0` along `+X`, counter-clockwise positive |
| Steering Angle (`steeringAngle`) | `rad` | Front wheel angle bounded by `[-maxSteeringAngle, +maxSteeringAngle]` |
| Linear Speed (`speed`) | `m/s` | Signed longitudinal velocity (`[-maxReverseSpeed, +maxSpeed]`) |
| Acceleration (`acceleration`) | `m/s²` | Signed longitudinal acceleration |
| Time (`simulationTime`, `dt`) | `s` | Exact integer-step clock `stepCount * timeStep` |

**Qt Scene Mapping (`SimulationView`):**
`SimulationView` converts world meters `(x, y)` into Qt Graphics View scene coordinates `(x, -y)` and converts heading `theta` to `-qRadiansToDegrees(theta)` so all top-down geometry, vehicle orientations, and text overlays remain upright without mirroring fonts.
