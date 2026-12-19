import React, { useCallback, useEffect, useRef, useState } from 'react';
import { Brain, Gauge, MessageSquareText, ShieldAlert, Sparkles } from 'lucide-react';
import type { SimulationSnapshot } from '../types';

interface AIAnalysis {
  sim_time_s: number;
  terrain_classification: {
    surface_class: string;
    confidence: number;
    friction: number;
    rolling_resistance: number;
    visibility_m: number;
  };
  classified_obstacles: Array<{
    id: number;
    label: string;
    predicted_class: string;
    confidence: number;
    model_used: string;
  }>;
  collision_risk: {
    risk_pct: number;
    min_ttc_s: number | null;
    nearest_distance_m: number;
    nearest_object: string;
    level: string;
  };
  route_cost_weights: {
    astar_cost_multiplier: number;
    reroute_recommended: boolean;
  };
  speed_optimization: {
    optimal_speed_mps: number;
    current_speed_mps: number;
    eco_mode_active: boolean;
  };
  decision: {
    action: 'PROCEED' | 'YIELD' | 'REROUTE' | 'EMERGENCY_BRAKE';
    reason: string;
    target_vehicle: string;
  };
}

interface LogEntry {
  t: number;
  action: string;
  reason: string;
}

interface Props {
  snapshot: SimulationSnapshot | null;
}

export const AICopilotPanel: React.FC<Props> = ({ snapshot }) => {
  const [aiOnline, setAiOnline] = useState(false);
  const [analysis, setAnalysis] = useState<AIAnalysis | null>(null);
  const [explanation, setExplanation] = useState<string>(
    'Click "Explain Live State" or place an obstacle ahead to see AI reasoning.'
  );
  const [explaining, setExplaining] = useState(false);
  const [decisionLog, setDecisionLog] = useState<LogEntry[]>([]);
  const lastActionRef = useRef<string>('');
  const snapshotRef = useRef<SimulationSnapshot | null>(null);
  snapshotRef.current = snapshot;

  // Non-blocking periodic AI analysis (~1.5 Hz so C++ 50 Hz loop stays untouched)
  useEffect(() => {
    const id = window.setInterval(async () => {
      const snap = snapshotRef.current;
      if (!snap) return;
      try {
        const res = await fetch('/api/ai/analyze', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ snapshot: snap })
        });
        if (!res.ok) {
          setAiOnline(false);
          return;
        }
        const data: AIAnalysis = await res.json();
        setAiOnline(true);
        setAnalysis(data);
        const key = `${data.decision.action}:${data.decision.reason}`;
        if (key !== lastActionRef.current) {
          lastActionRef.current = key;
          setDecisionLog((prev) => [
            { t: data.sim_time_s, action: data.decision.action, reason: data.decision.reason },
            ...prev.slice(0, 11)
          ]);
        }
      } catch {
        setAiOnline(false);
      }
    }, 650);
    return () => window.clearInterval(id);
  }, []);

  const handleExplain = useCallback(async () => {
    const snap = snapshotRef.current;
    if (!snap) return;
    setExplaining(true);
    try {
      const res = await fetch('/api/ai/explain', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ snapshot: snap, question: 'Explain the current vehicle decision and risk.' })
      });
      if (res.ok) {
        const data = await res.json();
        setExplanation(data.explanation);
        if (data.analysis) setAnalysis(data.analysis);
        setAiOnline(true);
      } else {
        setExplanation('AI service returned an error. Ensure ai_service is running on port 8000.');
      }
    } catch {
      setExplanation('AI service offline. Start uvicorn ai_service.main:app --port 8000.');
    } finally {
      setExplaining(false);
    }
  }, []);

  const riskPct = analysis?.collision_risk.risk_pct ?? 0;
  const action = analysis?.decision.action ?? 'PROCEED';
  const badgeStyle =
    action === 'EMERGENCY_BRAKE'
      ? 'bg-rose-500/20 text-rose-300 border-rose-500/40'
      : action === 'REROUTE'
      ? 'bg-amber-500/20 text-amber-300 border-amber-500/40'
      : action === 'YIELD'
      ? 'bg-sky-500/20 text-sky-300 border-sky-500/40'
      : 'bg-emerald-500/20 text-emerald-300 border-emerald-500/40';

  const barColor =
    riskPct >= 75 ? 'bg-rose-500' : riskPct >= 45 ? 'bg-amber-500' : riskPct >= 25 ? 'bg-sky-400' : 'bg-emerald-500';

  return (
    <section className="space-y-4 rounded-xl border border-indigo-500/30 bg-slate-900/75 p-4">
      <div className="flex flex-wrap items-center justify-between gap-2 border-b border-slate-800 pb-3">
        <div className="flex items-center gap-2">
          <div className="flex h-8 w-8 items-center justify-center rounded-lg bg-indigo-500/20 text-indigo-300">
            <Brain className="h-4 w-4" />
          </div>
          <div>
            <h2 className="text-sm font-semibold text-white">AutoSimX AI Copilot & Decision Engine</h2>
            <p className="text-[11px] text-slate-400">
              Non-blocking FastAPI + Scikit-Learn layer ({aiOnline ? 'Connected · Port 8000' : 'Waiting for port 8000'})
            </p>
          </div>
        </div>

        <div className="flex items-center gap-2">
          <span className={`rounded-full border px-2.5 py-0.5 text-[11px] font-semibold ${badgeStyle}`}>
            {action}
          </span>
          <button
            onClick={handleExplain}
            disabled={explaining}
            className="flex items-center gap-1.5 rounded-lg bg-indigo-600 px-3 py-1.5 text-xs font-medium text-white hover:bg-indigo-500 disabled:opacity-50"
          >
            <Sparkles className="h-3.5 w-3.5" />
            {explaining ? 'Analyzing…' : 'Explain Live State'}
          </button>
        </div>
      </div>

      <div className="grid gap-4 md:grid-cols-3">
        {/* Collision Risk Gauge */}
        <div className="space-y-2 rounded-lg border border-slate-800 bg-slate-950/60 p-3">
          <div className="flex items-center justify-between text-xs text-slate-400">
            <span className="flex items-center gap-1.5"><ShieldAlert className="h-3.5 w-3.5 text-amber-400" /> Collision Risk</span>
            <span className="font-semibold tabular-nums text-white">{riskPct.toFixed(0)}%</span>
          </div>
          <div className="h-2.5 w-full overflow-hidden rounded-full bg-slate-800">
            <div className={`h-full rounded-full transition-all duration-300 ${barColor}`} style={{ width: `${Math.max(2, riskPct)}%` }} />
          </div>
          <div className="flex items-center justify-between text-[11px] text-slate-400">
            <span>TTC: <b className="text-slate-200">{analysis?.collision_risk.min_ttc_s != null ? `${analysis.collision_risk.min_ttc_s.toFixed(2)}s` : 'Clear'}</b></span>
            <span>A* Cost ×<b className="text-slate-200">{analysis?.route_cost_weights.astar_cost_multiplier.toFixed(2) ?? '1.00'}</b></span>
          </div>
        </div>

        {/* Terrain & Speed Optimization */}
        <div className="space-y-1.5 rounded-lg border border-slate-800 bg-slate-950/60 p-3 text-xs">
          <div className="flex items-center gap-1.5 text-slate-400">
            <Gauge className="h-3.5 w-3.5 text-emerald-400" /> AI Terrain & Speed Optimizer
          </div>
          <div className="text-slate-200">
            Surface: <b>{analysis?.terrain_classification.surface_class ?? '—'}</b>
            {analysis && (
              <span className="ml-1.5 text-[11px] text-emerald-400">
                ({Math.round(analysis.terrain_classification.confidence * 100)}%)
              </span>
            )}
          </div>
          <div className="text-slate-300">
            Optimal Target: <b className="text-emerald-400 tabular-nums">{analysis?.speed_optimization.optimal_speed_mps.toFixed(1) ?? '—'} m/s</b>
          </div>
        </div>

        {/* Classified Obstacles */}
        <div className="space-y-1.5 rounded-lg border border-slate-800 bg-slate-950/60 p-3 text-xs">
          <div className="text-slate-400">Classified Obstacles (Scikit-Learn)</div>
          <div className="flex flex-wrap gap-1.5">
            {(analysis?.classified_obstacles ?? []).length === 0 ? (
              <span className="text-[11px] text-slate-500">No obstacles in field</span>
            ) : (
              analysis?.classified_obstacles.map((o) => (
                <span key={o.id} className="rounded bg-slate-800 px-2 py-0.5 text-[11px] text-slate-200">
                  {o.predicted_class} · {Math.round(o.confidence * 100)}%
                </span>
              ))
            )}
          </div>
        </div>
      </div>

      {/* Plain-English Copilot Explanation */}
      <div className="rounded-lg border border-indigo-500/25 bg-indigo-950/25 p-3 text-xs text-slate-200">
        <div className="mb-1 flex items-center gap-1.5 font-semibold text-indigo-300">
          <MessageSquareText className="h-3.5 w-3.5" /> Natural-Language Analysis
        </div>
        <p className="leading-relaxed text-slate-200">{explanation}</p>
      </div>

      {/* Decision Log */}
      {decisionLog.length > 0 && (
        <div className="max-h-32 overflow-y-auto rounded-lg border border-slate-800 bg-slate-950/60 p-2.5 text-[11px]">
          <div className="mb-1.5 font-semibold text-slate-400">AI Decision Log</div>
          <div className="space-y-1">
            {decisionLog.map((entry, idx) => (
              <div key={`${entry.t}-${idx}`} className="flex items-start gap-2 text-slate-300">
                <span className="w-12 shrink-0 tabular-nums text-slate-500">{entry.t.toFixed(1)}s</span>
                <span className="w-28 shrink-0 font-semibold text-indigo-300">{entry.action}</span>
                <span>{entry.reason}</span>
              </div>
            ))}
          </div>
        </div>
      )}
    </section>
  );
};
