export interface VehicleInfo {
  id: string;
  x_m: number;
  y_m: number;
  heading_rad: number;
  speed_mps: number;
  accel_mps2: number;
  planner_status?: string;
  behavior_state?: string;
  v2v_signal: string;
  path_point?: number;
}

export interface ObstacleInfo {
  id: number;
  type: string;
  label: string;
  x_m: number;
  y_m: number;
  length_m: number;
  width_m: number;
  heading_rad: number;
}

export interface SimulationSnapshot {
  sim_time_s: number;
  sim_status?: 'RUNNING' | 'PAUSED' | 'STOPPED';
  step_count: number;
  mode: string;
  scenario_name: string;
  environment?: {
    terrain: string;
    weather: string;
    visibility_m: number;
    friction_multiplier: number;
    rolling_resistance_multiplier: number;
    fuel_rate_multiplier: number;
    speed_cap_multiplier: number;
  };
  vehicle_telemetry?: {
    fuel_percent: number;
    battery_percent: number;
    engine_temp_c: number;
    distance_traveled_m: number;
    gps_lat: number;
    gps_lon: number;
    route_recalculations: number;
  };
  risk_assessment?: {
    safety_score: number;
    risk_level: string;
    min_clearance_m: number;
    collision_count: number;
    emergency_brake_count: number;
  };
  egos: VehicleInfo[];
  traffic_vehicles: VehicleInfo[];
  static_obstacles?: ObstacleInfo[];
  pipeline?: {
    physics_ticks: number;
    navigation_cycles: number;
    obstacle_checks: number;
    telemetry_snapshots: number;
    events_processed: number;
    last_astar_us: number;
    last_dijkstra_us: number;
    last_astar_expanded: number;
    last_dijkstra_expanded: number;
  };
}

export interface DashboardStats {
  total_simulations: number;
  active_vehicles: number;
  success_rate_pct: number;
  collision_incidents: number;
  avg_duration_s: number;
  storage_mode: string;
}

export interface BenchmarkEntry {
  algorithm: string;
  graph_size: number;
  runs: number;
  distance_m: number;
  avg_time_us: number;
  p95_time_us: number;
  nodes_expanded: number;
  path_efficiency: number;
}

export interface BenchmarkResponse {
  source: string;
  algorithms: BenchmarkEntry[];
}
