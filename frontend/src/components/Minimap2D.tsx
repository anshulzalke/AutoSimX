import React, { useEffect, useRef } from 'react';
import type { SimulationSnapshot } from '../types';

interface Props {
  snapshot: SimulationSnapshot | null;
  terrain: string;
}

export const Minimap2D: React.FC<Props> = ({ snapshot, terrain }) => {
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const trailsRef = useRef<Map<string, Array<{ x: number; y: number }>>>(new Map());

  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;

    const w = canvas.width;
    const h = canvas.height;
    const worldSpan = 130; // meters visible across minimap
    const toX = (wx: number) => w / 2 + (wx / worldSpan) * w;
    const toY = (wy: number) => h / 2 - (wy / worldSpan) * h;

    const isAg = terrain === 'agricultural_field' || terrain === 'rough_terrain';

    // Background base
    ctx.fillStyle = isAg ? '#cbb682' : '#d8e0d3';
    ctx.fillRect(0, 0, w, h);

    if (isAg) {
      // Crop row blocks (matching Reference 1 top-down orchard/field look)
      ctx.fillStyle = '#5c7c41';
      for (let gx = -56; gx <= 56; gx += 4) {
        if (Math.abs(gx) < 6) continue; // dirt cross track
        for (let gy = -56; gy <= 56; gy += 4) {
          if (Math.abs(gy) < 6) continue;
          ctx.fillRect(toX(gx) - 2, toY(gy) - 2, 4, 4);
        }
      }
      // Dirt farm tracks
      ctx.fillStyle = '#d4b46c';
      ctx.fillRect(0, toY(4), w, (8 / worldSpan) * h);
      ctx.fillRect(toX(-4), 0, (8 / worldSpan) * w, h);
    } else {
      // Asphalt cross intersection
      ctx.fillStyle = '#475569';
      const rw = (10 / worldSpan) * w;
      ctx.fillRect(0, h / 2 - rw / 2, w, rw);
      ctx.fillRect(w / 2 - rw / 2, 0, rw, h);

      ctx.strokeStyle = '#f8fafc';
      ctx.setLineDash([4, 4]);
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(0, h / 2);
      ctx.lineTo(w, h / 2);
      ctx.moveTo(w / 2, 0);
      ctx.lineTo(w / 2, h);
      ctx.stroke();
      ctx.setLineDash([]);
    }

    // Subtle border grid
    ctx.strokeStyle = 'rgba(15, 23, 42, 0.12)';
    ctx.lineWidth = 1;
    ctx.strokeRect(0.5, 0.5, w - 1, h - 1);

    if (!snapshot) return;

    // Obstacles
    for (const obs of snapshot.static_obstacles ?? []) {
      const ox = toX(obs.x_m);
      const oy = toY(obs.y_m);
      ctx.fillStyle =
        obs.type === 'tree'
          ? '#15803d'
          : obs.type === 'roadblock'
          ? '#ea580c'
          : obs.type === 'pedestrian'
          ? '#e11d48'
          : '#57534e';
      ctx.beginPath();
      ctx.arc(ox, oy, 4.5, 0, Math.PI * 2);
      ctx.fill();
    }

    const vehicles = [
      ...snapshot.egos.map((v, idx) => ({ v, color: idx === 0 ? '#dc2626' : '#2563eb' })),
      ...snapshot.traffic_vehicles.map((v) => ({ v, color: '#16a34a' }))
    ];

    for (const { v, color } of vehicles) {
      let trail = trailsRef.current.get(v.id);
      if (!trail) {
        trail = [];
        trailsRef.current.set(v.id, trail);
      }
      const last = trail[trail.length - 1];
      if (!last || Math.hypot(v.x_m - last.x, v.y_m - last.y) > 0.8) {
        trail.push({ x: v.x_m, y: v.y_m });
        if (trail.length > 60) trail.shift();
      }

      if (trail.length > 1) {
        ctx.strokeStyle = color + 'aa';
        ctx.lineWidth = 1.8;
        ctx.beginPath();
        trail.forEach((p, i) => {
          if (i === 0) ctx.moveTo(toX(p.x), toY(p.y));
          else ctx.lineTo(toX(p.x), toY(p.y));
        });
        ctx.stroke();
      }

      // Draw directional vehicle marker
      ctx.save();
      ctx.translate(toX(v.x_m), toY(v.y_m));
      ctx.rotate(-v.heading_rad);
      ctx.fillStyle = color;
      ctx.strokeStyle = '#ffffff';
      ctx.lineWidth = 1.4;
      ctx.beginPath();
      ctx.moveTo(7, 0);
      ctx.lineTo(-5, -4.5);
      ctx.lineTo(-3, 0);
      ctx.lineTo(-5, 4.5);
      ctx.closePath();
      ctx.fill();
      ctx.stroke();
      ctx.restore();
    }
  }, [snapshot, terrain]);

  return (
    <div className="flex flex-col overflow-hidden rounded-xl border border-slate-700/80 bg-slate-900/70">
      <div className="flex items-center justify-between border-b border-slate-800 px-3 py-2">
        <span className="text-xs font-semibold text-slate-200">2D Live Route Map</span>
        <span className="rounded bg-slate-800 px-1.5 py-0.5 text-[10px] font-medium text-emerald-400">
          {terrain === 'agricultural_field' ? 'Crop Rows' : 'Intersection'}
        </span>
      </div>
      <div className="flex items-center justify-center bg-slate-950/60 p-2">
        <canvas ref={canvasRef} width={320} height={240} className="w-full rounded-lg border border-slate-800" />
      </div>
    </div>
  );
};
