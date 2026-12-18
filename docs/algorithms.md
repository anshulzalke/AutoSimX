# AutoSimX Algorithms

## 1. Kinematic Bicycle Model (`physics/KinematicBicycleModel`)

Models planar rear-axle vehicle kinematics with steering slew-rate limiting and longitudinal dynamics:

- **Steering Slew & Clamp:**
  $$\delta_{k+1} = \mathrm{clamp}\!\left(\delta_k + \mathrm{clamp}(\delta_{\text{cmd}} - \delta_k,\; -\dot{\delta}_{\max} \Delta t,\; \dot{\delta}_{\max} \Delta t),\; -\delta_{\max},\; \delta_{\max}\right)$$
- **Longitudinal Update:** Applies `brake * maxDeceleration` (clamped at zero speed), `throttle * maxAcceleration`, or passive `rollingDeceleration`, clamped to `[-maxReverseSpeed, maxSpeed]`.
- **Midpoint Integration:**
  $$v_{\text{avg}} = \frac{v_k + v_{k+1}}{2}, \qquad \dot{\psi} = \frac{v_{\text{avg}}}{L} \tan(\delta_{k+1})$$
  $$x_{k+1} = x_k + v_{\text{avg}} \cos\!\left(\psi_k + \frac{1}{2}\dot{\psi}\Delta t\right)\Delta t, \qquad y_{k+1} = y_k + v_{\text{avg}} \sin\!\left(\psi_k + \frac{1}{2}\dot{\psi}\Delta t\right)\Delta t$$
  $$\psi_{k+1} = \mathrm{wrap}_{[-\pi,\pi]}(\psi_k + \dot{\psi}\Delta t)$$

---

## 2. Global Route Planner (`planning/AStarPlanner`)

- Operates on `world::RoadGraph` with directed edges weighted by Euclidean segment length (`m`).
- Uses a min-heap priority queue ordering $f(n) = g(n) + h(n)$ with admissible Euclidean heuristic $h(n) = \|p_n - p_{\text{goal}}\|_2$.
- Returns `RouteResult{found, nodeIds, waypoints, totalDistance, errorMessage}`. Unreachable or invalid node pairs explicitly return `found = false` with an error message.

---

## 3. Pure Pursuit Controller (`control/PurePursuitController`)

- Tracks a monotonic closest-segment index along the global polyline.
- Computes adaptive look-ahead distance $L_d = \mathrm{clamp}(L_{\min} + k_v |v|,\; L_{\min},\; L_{\max})$ (`minLookAhead` floor prevents zero division).
- Solves exact circle-segment intersection forward along the route, transforms the target $(x_t, y_t)$ into the ego frame $(x_{\text{loc}}, y_{\text{loc}})$, and commands:
  $$\delta = \mathrm{clamp}\!\left(\mathrm{atan2}(2 L \sin\alpha,\; L_d),\; -\delta_{\max},\; \delta_{\max}\right), \qquad \alpha = \mathrm{atan2}(y_{\text{loc}}, x_{\text{loc}})$$
  (If $x_{\text{loc}} < 0$, commands maximum steering toward $\mathrm{sign}(y_{\text{loc}})$.)

---

## 4. Longitudinal PID Controller (`control/PIDController`)

- Discrete PID computing desired acceleration $a_{\text{cmd}} \in [-a_{\text{decel}}, a_{\text{accel}}]$ from speed error $e = v_{\text{ref}} - v$.
- **Conditional-Integration Anti-Windup:** Freezes the integral accumulator whenever the unclamped output exceeds `[minOutput, maxOutput]` in the same direction as the current error, and bounds the integral state to `[-maxIntegral, maxIntegral]`.

---

## 5. Dynamic Window Approach (`planning/DWAPlanner`)

- Samples a deterministic `(v, delta)` grid (`6 x 17` by default) within dynamic acceleration and steering-rate limits over `controlWindowDt = 0.35 s`.
- Rolls out each candidate over `predictionHorizon = 2.4 s` (`simulationStep = 0.10 s`) using `KinematicBicycleModel`.
- **Hard Safety & Corridor Rejection:** Discards any rollout that comes within `safetyMargin` (`0.40 m`) of any sensed obstacle OBB, deviates laterally beyond `maxCorridorDeviation` (`4.6 m`) from the reference route, or fails to make forward progress (`progress <= 1.2 m` or `headingErr > 1.20 rad`).
- **Objective Function:**
  $$J = w_g \cdot \hat{p}_{\text{goal}} + w_h \cdot \text{align} + w_c \cdot \hat{c}_{\text{obs}} + w_v \cdot \hat{v} - w_s \cdot \text{smoothness}$$
- **SafeStop:** If zero candidates pass safety filtering, returns `DWAResult::Status::SafeStop` (`targetSpeed = 0.0`) and commands full braking.

---

## 6. Virtual Perception & SAT Collision / AEB (`perception/VirtualSensor`, `safety/CollisionDetector`)

- **`VirtualSensor`:** Casts `61` rays evenly across `120°` FOV up to `35 m` using exact ray-vs-OBB slab intersections in each target's local frame against static obstacles and traffic vehicles.
- **`CollisionDetector`:** Implements Separating Axis Theorem (SAT) across the 4 local axes of two OBBs, plus exact minimum polygon edge-to-vertex Euclidean distance when disjoint.
- **Emergency Braking (AEB):** Projects a forward swept OBB of reach $d_{\text{stop}} = \frac{v^2}{2 (0.75 \, a_{\text{decel}})} + 1.4\text{ m}$ ahead of the vehicle (`v >= 0`); any sensed obstacle overlapping this corridor overrides throttle with full braking (`brake = 1.0`).
