import React from 'react';
import { RefreshCw } from 'lucide-react';
import type { BenchmarkResponse } from '../types';

interface Props {
  data: BenchmarkResponse | null;
  loading: boolean;
  onRefresh: () => void;
}

export const BenchmarkView: React.FC<Props> = ({ data, loading, onRefresh }) => {
  const rows = data?.algorithms ?? [];
  const maxTime = Math.max(...rows.map((r) => r.avg_time_us), 1);

  return (
    <div className="space-y-4 rounded-xl border border-slate-800 bg-slate-900/60 p-5">
      <div className="flex items-center justify-between">
        <div>
          <h2 className="text-lg font-semibold text-white">Algorithm Performance Benchmarks</h2>
          <p className="text-xs text-slate-400">
            Live C++20 measurements from <code className="text-emerald-400">/api/analytics/benchmarks</code> (A* vs. Dijkstra vs. DWA)
          </p>
        </div>
        <button
          onClick={onRefresh}
          disabled={loading}
          className="flex items-center gap-1.5 rounded-lg border border-slate-700 bg-slate-800 px-3 py-1.5 text-xs font-medium text-slate-200 hover:bg-slate-700 disabled:opacity-50"
        >
          <RefreshCw className={`h-3.5 w-3.5 ${loading ? 'animate-spin' : ''}`} />
          Re-run C++ Benchmark
        </button>
      </div>

      <div className="overflow-x-auto">
        <table className="w-full text-left text-sm">
          <thead>
            <tr className="border-b border-slate-800 text-xs uppercase tracking-wider text-slate-400">
              <th className="py-2 pr-4">Algorithm</th>
              <th className="py-2 pr-4">Size</th>
              <th className="py-2 pr-4">Expanded</th>
              <th className="py-2 pr-4">Distance (m)</th>
              <th className="py-2 pr-4">Avg Time (µs)</th>
              <th className="py-2 pr-4">P95 (µs)</th>
              <th className="py-2">Efficiency</th>
            </tr>
          </thead>
          <tbody className="divide-y divide-slate-800/70">
            {rows.map((r, i) => (
              <tr key={`${r.algorithm}-${r.graph_size}-${i}`} className="text-slate-200">
                <td className="py-2.5 pr-4 font-medium text-white">{r.algorithm}</td>
                <td className="py-2.5 pr-4 tabular-nums">{r.graph_size}</td>
                <td className="py-2.5 pr-4 tabular-nums">{r.nodes_expanded}</td>
                <td className="py-2.5 pr-4 tabular-nums">{r.distance_m.toFixed(2)}</td>
                <td className="py-2.5 pr-4 tabular-nums text-emerald-400">{r.avg_time_us.toFixed(2)}</td>
                <td className="py-2.5 pr-4 tabular-nums">{r.p95_time_us.toFixed(2)}</td>
                <td className="py-2.5 tabular-nums">{(r.path_efficiency * 100).toFixed(1)}%</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>

      <div className="space-y-2 pt-2">
        <div className="text-xs font-medium text-slate-400">Execution Time Comparison (µs, lower is faster)</div>
        {rows.map((r, i) => {
          const pct = Math.max(2, (r.avg_time_us / maxTime) * 100);
          const color =
            r.algorithm === 'A*' ? 'bg-emerald-500' : r.algorithm === 'Dijkstra' ? 'bg-sky-500' : 'bg-amber-500';
          return (
            <div key={`bar-${i}`} className="flex items-center gap-3 text-xs">
              <div className="w-28 shrink-0 text-slate-300">
                {r.algorithm} ({r.graph_size})
              </div>
              <div className="h-3 flex-1 overflow-hidden rounded-full bg-slate-800">
                <div className={`h-full rounded-full ${color}`} style={{ width: `${pct}%` }} />
              </div>
              <div className="w-20 text-right tabular-nums text-slate-300">{r.avg_time_us.toFixed(1)} µs</div>
            </div>
          );
        })}
      </div>
    </div>
  );
};
