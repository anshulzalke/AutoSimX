-- AutoSimX PostgreSQL Schema
-- Stores simulation runs, collision incidents, and real algorithm benchmarks.

CREATE TABLE IF NOT EXISTS simulation_runs (
    id BIGSERIAL PRIMARY KEY,
    scenario_name TEXT NOT NULL,
    terrain TEXT NOT NULL DEFAULT 'normal_road',
    weather TEXT NOT NULL DEFAULT 'clear',
    started_at TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    ended_at TIMESTAMPTZ,
    duration_s DOUBLE PRECISION NOT NULL DEFAULT 0.0,
    active_vehicles INTEGER NOT NULL DEFAULT 0,
    collisions INTEGER NOT NULL DEFAULT 0,
    success BOOLEAN NOT NULL DEFAULT TRUE,
    safety_score DOUBLE PRECISION NOT NULL DEFAULT 100.0
);

CREATE TABLE IF NOT EXISTS collision_incidents (
    id BIGSERIAL PRIMARY KEY,
    run_id BIGINT REFERENCES simulation_runs(id) ON DELETE CASCADE,
    sim_time_s DOUBLE PRECISION NOT NULL,
    vehicle_id TEXT NOT NULL,
    obstacle_type TEXT NOT NULL DEFAULT 'generic',
    x_m DOUBLE PRECISION NOT NULL,
    y_m DOUBLE PRECISION NOT NULL,
    min_clearance_m DOUBLE PRECISION NOT NULL DEFAULT 0.0,
    recorded_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS benchmark_reports (
    id BIGSERIAL PRIMARY KEY,
    algorithm TEXT NOT NULL,
    graph_size INTEGER NOT NULL,
    nodes_expanded INTEGER NOT NULL,
    distance_m DOUBLE PRECISION NOT NULL,
    avg_time_us DOUBLE PRECISION NOT NULL,
    p95_time_us DOUBLE PRECISION NOT NULL,
    path_efficiency DOUBLE PRECISION NOT NULL,
    measured_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE INDEX IF NOT EXISTS idx_collision_run_id ON collision_incidents(run_id);
CREATE INDEX IF NOT EXISTS idx_benchmark_algo ON benchmark_reports(algorithm);
