import React, { useCallback, useEffect, useRef, useState } from 'react';
import {
  Activity, Battery, Camera, Cpu, Flame, Fuel, MapPin, Play, Plus, RotateCcw, ShieldCheck, Square, Tractor
} from 'lucide-react';
import { AICopilotPanel } from './components/AICopilotPanel';
import { BenchmarkView } from './components/BenchmarkView';
import { Minimap2D } from './components/Minimap2D';
import { type CameraMode, SimulationCanvas3D } from './components/SimulationCanvas3D';
import type { BenchmarkResponse, DashboardStats, SimulationSnapshot } from './types';

export default function App() {
  const [snapshot, setSnapshot] = useState<SimulationSnapshot | null>(null);
  const [stats, setStats] = useState<DashboardStats | null>(null);
  const [benchmarks, setBenchmarks] = useState<BenchmarkResponse | null>(null);
  const [benchLoading, setBenchLoading] = useState(false);
  const [wsConnected, setWsConnected] = useState(false);
  const [simStatus, setSimStatus] = useState<'RUNNING' | 'PAUSED' | 'STOPPED'>('STOPPED');
  const [terrain, setTerrain] = useState('agricultural_field');
  const [weather, setWeather] = useState('clear');
  const [cameraMode, setCameraMode] = useState<CameraMode>('orbit');
  const [obstacleType, setObstacleType] = useState('rock');
  const [activeTab, setActiveTab] = useState<'sim' | 'benchmarks'>('sim');
  const mountedRef = useRef(true);

  const applySnapshot = useCallback((parsed: SimulationSnapshot) => {
    setSnapshot(parsed);
    if (parsed.sim_status) setSimStatus(parsed.sim_status);
  }, []);

  const fetchState = useCallback(async () => {
    try {
      const res = await fetch('/api/simulation/state');
      if (res.ok && mountedRef.current) applySnapshot(await res.json());
    } catch {
      // backend offline
    }
  }, [applySnapshot]);

  const fetchStats = useCallback(async () => {
    try {
      const res = await fetch('/api/dashboard/stats');
      if (res.ok && mountedRef.current) setStats(await res.json());
    } catch {
      // backend offline
    }
  }, []);

  const fetchBenchmarks = useCallback(async () => {
    setBenchLoading(true);
    try {
      const res = await fetch('/api/analytics/benchmarks');
      if (res.ok && mountedRef.current) setBenchmarks(await res.json());
    } finally {
      if (mountedRef.current) setBenchLoading(false);
    }
  }, []);

  useEffect(() => {
    mountedRef.current = true;
    fetchState();
    fetchStats();
    fetchBenchmarks();
    const statsId = window.setInterval(fetchStats, 2000);
    // Keep polling lightweight state as backup if WS is temporarily unavailable
    const pollId = window.setInterval(fetchState, 600);
    return () => {
      mountedRef.current = false;
      window.clearInterval(statsId);
      window.clearInterval(pollId);
    };
  }, [fetchState, fetchStats, fetchBenchmarks]);

  // Auto-reconnecting WebSocket client (safe under React StrictMode)
  useEffect(() => {
    let ws: WebSocket | null = null;
    let reconnectTimer: number | null = null;
    let disposed = false;

    const connect = () => {
      if (disposed) return;
      const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
      const wsUrl = `${protocol}//${window.location.host}/ws/telemetry`;
      try {
        ws = new WebSocket(wsUrl);
        ws.onopen = () => {
          if (!disposed) setWsConnected(true);
        };
        ws.onmessage = (ev) => {
          if (disposed) return;
          try {
            const parsed: SimulationSnapshot = JSON.parse(ev.data);
            applySnapshot(parsed);
          } catch {
            // ignore malformed frame
          }
        };
        ws.onclose = () => {
          if (!disposed) {
            setWsConnected(false);
            reconnectTimer = window.setTimeout(connect, 1500);
          }
        };
        ws.onerror = () => {
          ws?.close();
        };
      } catch {
        setWsConnected(false);
        reconnectTimer = window.setTimeout(connect, 1500);
      }
    };
    connect();

    return () => {
      disposed = true;
      if (reconnectTimer) window.clearTimeout(reconnectTimer);
      ws?.close();
    };
  }, [applySnapshot]);

  const postAction = async (path: string, body?: object) => {
    const res = await fetch(path, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: body ? JSON.stringify(body) : undefined
    });
    if (res.ok) {
      const json = await res.json().catch(() => null);
      if (json?.snapshot) applySnapshot(json.snapshot);
      else if (json?.state?.sim_time_s !== undefined) applySnapshot(json.state);
      else if (json?.paused === true) setSimStatus('PAUSED');
      else if (json?.paused === false && json?.running) setSimStatus('RUNNING');
    }
    await fetchState();
    await fetchStats();
  };

  const handleTerrainChange = async (next: string) => {
    setTerrain(next);
    await postAction('/api/environment', { terrain: next, weather, switch_scenario: true });
  };

  const handleWeatherChange = async (next: string) => {
    setWeather(next);
    await postAction('/api/environment', { terrain, weather: next });
  };

  const handleAddObstacle = async (placeAhead = false) => {
    const x = Math.round((Math.random() - 0.5) * 32);
    const y = Math.round((Math.random() - 0.5) * 32);
    await postAction('/api/obstacles', {
      type: obstacleType,
      x,
      y,
      place_ahead: placeAhead,
      ahead_distance_m: 10.0,
      length: obstacleType === 'roadblock' ? 3.2 : 2.0,
      width: 1.8,
      label: `Live-${obstacleType}`
    });
  };

  const handleAddTractor = async () => {
    await postAction('/api/vehicles', {
      label: `Live-Tractor-${Math.floor(Math.random() * 90 + 10)}`,
      x: -20,
      y: 12,
      heading: 0,
      speed: 5.5
    });
  };

  const tel = snapshot?.vehicle_telemetry;
  const risk = snapshot?.risk_assessment;
  const isAg = terrain === 'agricultural_field' || terrain === 'rough_terrain';

  const mapStatus = (speed: number, raw?: string, sig?: string) => {
    if (simStatus === 'PAUSED') return 'PAUSED';
    if (raw === 'EmergencyBrake' || sig === 'STOP') return 'BRAKING';
    if (sig === 'YIELD') return 'YIELD';
    if (Math.abs(speed) < 0.15) return 'IDLE';
    return 'DRIVING';
  };

  const entityRows = [
    ...(snapshot?.egos ?? []).map((v) => ({
      name: v.id,
      type: isAg || v.id.toLowerCase().includes('tractor') ? 'Autonomous Tractor' : 'Ego Vehicle',
      pathPoint: v.path_point ?? snapshot?.step_count ?? 0,
      speed: v.speed_mps,
      status: mapStatus(v.speed_mps, v.planner_status, v.v2v_signal)
    })),
    ...(snapshot?.traffic_vehicles ?? []).map((v) => ({
      name: v.id,
      type: isAg ? 'Farm Unit' : 'Traffic',
      pathPoint: v.path_point ?? snapshot?.step_count ?? 0,
      speed: v.speed_mps,
      status: mapStatus(v.speed_mps, v.behavior_state, v.v2v_signal)
    }))
  ];

  const statusColor =
    simStatus === 'RUNNING'
      ? 'bg-emerald-500/15 text-emerald-400 border-emerald-500/30'
      : simStatus === 'PAUSED'
      ? 'bg-amber-500/15 text-amber-400 border-amber-500/30'
      : 'bg-rose-500/15 text-rose-400 border-rose-500/30';

  return (
    <div className="min-h-screen bg-slate-950 text-slate-100">
      <header className="border-b border-slate-800 bg-slate-900/80 backdrop-blur">
        <div className="mx-auto flex max-w-7xl flex-wrap items-center justify-between gap-3 px-5 py-3">
          <div className="flex items-center gap-3">
            <div className="flex h-9 w-9 items-center justify-center rounded-lg bg-emerald-600/20 text-emerald-400">
              <Tractor className="h-5 w-5" />
            </div>
            <div>
              <h1 className="text-base font-bold tracking-tight text-white">AutoSimX Digital Twin</h1>
              <p className="text-[11px] text-slate-400">C++20 Autonomous Vehicle & Agricultural Simulation Platform</p>
            </div>
          </div>

          <div className="flex flex-wrap items-center gap-2">
            <span className={`inline-flex items-center gap-1.5 rounded-full border px-2.5 py-1 text-xs font-semibold ${statusColor}`}>
              <span className={`h-2 w-2 rounded-full ${simStatus === 'RUNNING' ? 'animate-pulse bg-emerald-400' : simStatus === 'PAUSED' ? 'bg-amber-400' : 'bg-rose-400'}`} />
              {simStatus}
            </span>
            <span
              className={`inline-flex items-center gap-1.5 rounded-full px-2.5 py-1 text-xs font-medium ${
                wsConnected ? 'bg-emerald-500/15 text-emerald-400' : 'bg-amber-500/15 text-amber-400'
              }`}
            >
              {wsConnected ? 'WS Live 15 Hz' : 'HTTP Polling'}
            </span>
            <button
              onClick={() => setActiveTab('sim')}
              className={`rounded-lg px-3 py-1.5 text-xs font-medium ${
                activeTab === 'sim' ? 'bg-emerald-600 text-white' : 'bg-slate-800 text-slate-300'
              }`}
            >
              3D Workspace
            </button>
            <button
              onClick={() => setActiveTab('benchmarks')}
              className={`rounded-lg px-3 py-1.5 text-xs font-medium ${
                activeTab === 'benchmarks' ? 'bg-emerald-600 text-white' : 'bg-slate-800 text-slate-300'
              }`}
            >
              Algorithm Benchmarks
            </button>
          </div>
        </div>
      </header>

      <main className="mx-auto max-w-7xl space-y-4 px-5 py-4">
        {/* Main Dashboard KPI Strip */}
        <section className="grid grid-cols-2 gap-3 md:grid-cols-5">
          {[
            { label: 'Total Simulations', value: stats?.total_simulations ?? '—', icon: Cpu },
            { label: 'Active Vehicles', value: stats?.active_vehicles ?? '—', icon: Activity },
            { label: 'Success Rate', value: stats ? `${stats.success_rate_pct.toFixed(1)}%` : '—', icon: ShieldCheck },
            { label: 'Collisions', value: stats?.collision_incidents ?? '—', icon: Flame },
            { label: 'Sim Time', value: snapshot ? `${snapshot.sim_time_s.toFixed(1)}s` : '—', icon: RotateCcw }
          ].map(({ label, value, icon: Icon }) => (
            <div key={label} className="rounded-xl border border-slate-800 bg-slate-900/60 p-3.5">
              <div className="flex items-center justify-between text-xs text-slate-400">
                <span>{label}</span>
                <Icon className="h-3.5 w-3.5 text-emerald-400" />
              </div>
              <div className="mt-1 text-xl font-semibold tabular-nums text-white">{value}</div>
            </div>
          ))}
        </section>

        {activeTab === 'sim' ? (
          <>
            <div className="grid gap-4 lg:grid-cols-3">
              {/* 3D Daylight Workspace */}
              <div className="space-y-3 lg:col-span-2">
                <SimulationCanvas3D
                  snapshot={snapshot}
                  terrain={terrain}
                  weather={weather}
                  cameraMode={cameraMode}
                />

                {/* Simulation & Camera Controls */}
                <div className="flex flex-wrap items-center justify-between gap-2 rounded-xl border border-slate-800 bg-slate-900/60 p-3">
                  <div className="flex flex-wrap items-center gap-2">
                    <button
                      onClick={() => postAction('/api/simulation/start')}
                      className="flex items-center gap-1.5 rounded-lg bg-emerald-600 px-3 py-1.5 text-xs font-medium text-white hover:bg-emerald-500"
                    >
                      <Play className="h-3.5 w-3.5" /> Start
                    </button>
                    <button
                      onClick={() => postAction('/api/simulation/stop')}
                      className="flex items-center gap-1.5 rounded-lg bg-amber-600 px-3 py-1.5 text-xs font-medium text-white hover:bg-amber-500"
                    >
                      <Square className="h-3.5 w-3.5" /> Pause
                    </button>
                    <button
                      onClick={() => postAction('/api/simulation/reset')}
                      className="flex items-center gap-1.5 rounded-lg bg-slate-700 px-3 py-1.5 text-xs font-medium text-white hover:bg-slate-600"
                    >
                      <RotateCcw className="h-3.5 w-3.5" /> Reset
                    </button>

                    <div className="mx-1 h-5 w-px bg-slate-700" />

                    <select
                      value={obstacleType}
                      onChange={(e) => setObstacleType(e.target.value)}
                      className="rounded-lg border border-slate-700 bg-slate-800 px-2.5 py-1.5 text-xs text-slate-200"
                    >
                      <option value="rock">Rock</option>
                      <option value="tree">Tree</option>
                      <option value="roadblock">Roadblock</option>
                      <option value="pedestrian">Pedestrian</option>
                    </select>
                    <button
                      onClick={() => handleAddObstacle(false)}
                      className="flex items-center gap-1 rounded-lg border border-slate-700 bg-slate-800 px-3 py-1.5 text-xs font-medium text-slate-200 hover:bg-slate-700"
                    >
                      <Plus className="h-3.5 w-3.5" /> Add Obstacle
                    </button>
                    <button
                      onClick={() => handleAddObstacle(true)}
                      className="flex items-center gap-1 rounded-lg border border-rose-700/60 bg-rose-950/60 px-3 py-1.5 text-xs font-medium text-rose-200 hover:bg-rose-900/60"
                    >
                      <Plus className="h-3.5 w-3.5" /> Place Ahead (AI Demo)
                    </button>
                    <button
                      onClick={handleAddTractor}
                      className="flex items-center gap-1 rounded-lg border border-emerald-700/60 bg-emerald-950/60 px-3 py-1.5 text-xs font-medium text-emerald-300 hover:bg-emerald-900/60"
                    >
                      <Tractor className="h-3.5 w-3.5" /> Spawn Tractor
                    </button>
                  </div>

                  {/* Camera Presets */}
                  <div className="flex items-center gap-1 rounded-lg border border-slate-800 bg-slate-950/80 p-1">
                    <Camera className="mx-1.5 h-3.5 w-3.5 text-slate-400" />
                    {([
                      ['orbit', 'Orbit'],
                      ['chase', 'Chase'],
                      ['topdown', 'Top-Down']
                    ] as const).map(([m, label]) => (
                      <button
                        key={m}
                        onClick={() => setCameraMode(m)}
                        className={`rounded px-2 py-1 text-[11px] font-medium ${
                          cameraMode === m ? 'bg-emerald-600 text-white' : 'text-slate-400 hover:text-white'
                        }`}
                      >
                        {label}
                      </button>
                    ))}
                  </div>
                </div>
              </div>

              {/* Right Column: 2D Minimap + Environment + Telemetry */}
              <aside className="space-y-3">
                <Minimap2D snapshot={snapshot} terrain={terrain} />

                <div className="grid grid-cols-2 gap-2 rounded-xl border border-slate-800 bg-slate-900/60 p-3.5">
                  <div>
                    <label className="mb-1 block text-[11px] text-slate-400">Terrain Profile</label>
                    <select
                      value={terrain}
                      onChange={(e) => handleTerrainChange(e.target.value)}
                      className="w-full rounded-lg border border-slate-700 bg-slate-800 px-2.5 py-1.5 text-xs text-white"
                    >
                      <option value="agricultural_field">Agricultural Field</option>
                      <option value="normal_road">City / Normal Road</option>
                      <option value="rough_terrain">Rough Terrain</option>
                      <option value="low_visibility">Low Visibility</option>
                    </select>
                  </div>
                  <div>
                    <label className="mb-1 block text-[11px] text-slate-400">Weather</label>
                    <select
                      value={weather}
                      onChange={(e) => handleWeatherChange(e.target.value)}
                      className="w-full rounded-lg border border-slate-700 bg-slate-800 px-2.5 py-1.5 text-xs text-white"
                    >
                      <option value="clear">Clear Daylight</option>
                      <option value="rain">Rain</option>
                      <option value="fog">Fog</option>
                      <option value="night">Night</option>
                    </select>
                  </div>
                </div>

                <div className="space-y-2 rounded-xl border border-slate-800 bg-slate-900/60 p-3.5 text-xs">
                  <div className="font-semibold text-white">Live Vehicle Telemetry</div>
                  <div className="flex items-center justify-between text-slate-300">
                    <span className="flex items-center gap-1.5"><Fuel className="h-3.5 w-3.5 text-amber-400" /> Fuel Level</span>
                    <span className="tabular-nums font-medium">{tel ? `${tel.fuel_percent.toFixed(2)}%` : '—'}</span>
                  </div>
                  <div className="flex items-center justify-between text-slate-300">
                    <span className="flex items-center gap-1.5"><Battery className="h-3.5 w-3.5 text-emerald-400" /> Battery SOC</span>
                    <span className="tabular-nums font-medium">{tel ? `${tel.battery_percent.toFixed(2)}%` : '—'}</span>
                  </div>
                  <div className="flex items-center justify-between text-slate-300">
                    <span className="flex items-center gap-1.5"><Flame className="h-3.5 w-3.5 text-rose-400" /> Engine Temp</span>
                    <span className="tabular-nums font-medium">{tel ? `${tel.engine_temp_c.toFixed(1)} °C` : '—'}</span>
                  </div>
                  <div className="flex items-center justify-between text-slate-300">
                    <span className="flex items-center gap-1.5"><ShieldCheck className="h-3.5 w-3.5 text-sky-400" /> Safety Score</span>
                    <span className="tabular-nums font-medium">{risk ? `${risk.safety_score.toFixed(1)} / 100` : '—'}</span>
                  </div>
                  <div className="flex items-center justify-between text-slate-300">
                    <span className="flex items-center gap-1.5"><MapPin className="h-3.5 w-3.5 text-indigo-400" /> GPS</span>
                    <span className="tabular-nums font-mono text-[11px]">
                      {tel ? `${tel.gps_lat.toFixed(5)}, ${tel.gps_lon.toFixed(5)}` : '—'}
                    </span>
                  </div>
                </div>

                <div className="rounded-xl border border-slate-800 bg-slate-900/60 p-3.5 text-xs text-slate-400">
                  <div className="font-semibold text-white">Multithreaded Pipeline</div>
                  <div className="mt-1.5 grid grid-cols-2 gap-1.5 tabular-nums">
                    <span>Physics ticks: <b className="text-emerald-400">{snapshot?.pipeline?.physics_ticks ?? 0}</b></span>
                    <span>Nav cycles: <b className="text-sky-400">{snapshot?.pipeline?.navigation_cycles ?? 0}</b></span>
                    <span>Obstacle checks: <b className="text-amber-400">{snapshot?.pipeline?.obstacle_checks ?? 0}</b></span>
                    <span>Events: <b className="text-slate-200">{snapshot?.pipeline?.events_processed ?? 0}</b></span>
                  </div>
                </div>
              </aside>
            </div>

            {/* AI Copilot & Decision Log */}
            <AICopilotPanel snapshot={snapshot} />

            {/* Live Entity Table (inspired by Reference 1) */}
            <section className="overflow-hidden rounded-xl border border-slate-800 bg-slate-900/60">
              <div className="flex items-center justify-between border-b border-slate-800 px-4 py-2.5">
                <h2 className="text-sm font-semibold text-white">Live Entity Data</h2>
                <span className="text-xs text-slate-400">{entityRows.length} active entities</span>
              </div>
              <div className="overflow-x-auto">
                <table className="w-full text-left text-xs">
                  <thead>
                    <tr className="border-b border-slate-800/80 text-[11px] uppercase tracking-wider text-slate-400">
                      <th className="px-4 py-2">Name</th>
                      <th className="px-4 py-2">Type</th>
                      <th className="px-4 py-2">Path Point</th>
                      <th className="px-4 py-2">Speed (m/s)</th>
                      <th className="px-4 py-2">Status</th>
                    </tr>
                  </thead>
                  <tbody className="divide-y divide-slate-800/60">
                    {entityRows.length === 0 ? (
                      <tr>
                        <td colSpan={5} className="px-4 py-4 text-center text-slate-500">
                          Waiting for telemetry stream from C++20 backend…
                        </td>
                      </tr>
                    ) : (
                      entityRows.map((row) => (
                        <tr key={row.name} className="hover:bg-slate-800/30">
                          <td className="px-4 py-2 font-medium text-white">{row.name}</td>
                          <td className="px-4 py-2 text-slate-300">{row.type}</td>
                          <td className="px-4 py-2 tabular-nums text-slate-300">{row.pathPoint}</td>
                          <td className="px-4 py-2 tabular-nums text-emerald-400">{row.speed.toFixed(2)}</td>
                          <td className="px-4 py-2">
                            <span className="rounded bg-slate-800 px-2 py-0.5 text-[11px] font-medium text-slate-200">
                              {row.status}
                            </span>
                          </td>
                        </tr>
                      ))
                    )}
                  </tbody>
                </table>
              </div>
            </section>
          </>
        ) : (
          <BenchmarkView data={benchmarks} loading={benchLoading} onRefresh={fetchBenchmarks} />
        )}
      </main>
    </div>
  );
}
