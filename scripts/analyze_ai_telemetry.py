#!/usr/bin/env python3
"""
Standalone AI-ready telemetry analyzer for AutoSimX live logs.
Reads data/autosimx_live_log.csv and prints speed stats, minimum clearance,
conflict/AEB/collision counts, and an overall safety score.
"""

from __future__ import annotations

import argparse
import csv
import json
import statistics
from pathlib import Path
from typing import Dict, List


def analyze_csv(csv_path: Path) -> Dict[str, object]:
    if not csv_path.exists():
        raise FileNotFoundError(f"Telemetry CSV not found: {csv_path}")

    rows: List[dict] = []
    with csv_path.open("r", newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        for row in reader:
            rows.append(row)

    if not rows:
        raise ValueError(f"Telemetry CSV is empty: {csv_path}")

    times = [float(r["sim_time_s"]) for r in rows]
    speeds_by_vehicle: Dict[str, List[float]] = {}
    clearances: List[float] = []
    conflict_rows = 0
    collision_events = 0
    aeb_events = 0
    signal_counts: Dict[str, int] = {}

    for r in rows:
        vid = r["vehicle_id"]
        spd = abs(float(r["speed_mps"]))
        dist = float(r["nearest_obstacle_dist_m"])
        col = int(r["collision_flag"])
        aeb = int(r["aeb_active"])
        sig = r.get("v2v_signal", "PROCEED")

        speeds_by_vehicle.setdefault(vid, []).append(spd)
        clearances.append(dist)
        signal_counts[sig] = signal_counts.get(sig, 0) + 1
        if dist < 4.0:
            conflict_rows += 1
        collision_events += col
        aeb_events += aeb

    all_speeds = [s for vals in speeds_by_vehicle.values() for s in vals]
    min_clearance = min(clearances)

    # Deterministic AI Safety Score [0, 100]
    score = 100.0
    if min_clearance < 8.0:
        score -= 35.0 * (1.0 - max(0.0, min(1.0, min_clearance / 8.0)))
    score -= min(25.0, aeb_events * 2.0)
    score -= min(50.0, collision_events * 20.0)
    score = max(0.0, min(100.0, score))

    per_vehicle = {
        vid: {
            "samples": len(vals),
            "avg_speed_mps": round(statistics.mean(vals), 3),
            "max_speed_mps": round(max(vals), 3),
            "min_speed_mps": round(min(vals), 3),
        }
        for vid, vals in sorted(speeds_by_vehicle.items())
    }

    return {
        "source_csv": str(csv_path),
        "total_rows": len(rows),
        "vehicle_count": len(speeds_by_vehicle),
        "sim_time_span_s": [round(min(times), 2), round(max(times), 2)],
        "overall_avg_speed_mps": round(statistics.mean(all_speeds), 3),
        "overall_max_speed_mps": round(max(all_speeds), 3),
        "min_clearance_m": round(min_clearance, 3),
        "near_conflict_samples_lt_4m": conflict_rows,
        "collision_samples": collision_events,
        "aeb_active_samples": aeb_events,
        "v2v_signal_counts": signal_counts,
        "ai_safety_score": round(score, 2),
        "per_vehicle": per_vehicle,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Analyze AutoSimX live AI telemetry CSV.")
    parser.add_argument(
        "--csv",
        type=Path,
        default=Path("data/autosimx_live_log.csv"),
        help="Path to AutoSimX live CSV log (default: data/autosimx_live_log.csv)",
    )
    parser.add_argument("--json", action="store_true", help="Output summary as JSON.")
    args = parser.parse_args()

    summary = analyze_csv(args.csv)
    if args.json:
        print(json.dumps(summary, indent=2))
        return 0

    print("=== AutoSimX AI Telemetry Summary ===")
    print(f"File:                {summary['source_csv']}")
    print(f"Total Rows:          {summary['total_rows']} ({summary['vehicle_count']} vehicles)")
    print(f"Time Span (s):       {summary['sim_time_span_s'][0]} -> {summary['sim_time_span_s'][1]}")
    print(f"Avg / Max Speed:     {summary['overall_avg_speed_mps']} / {summary['overall_max_speed_mps']} m/s")
    print(f"Minimum Clearance:   {summary['min_clearance_m']} m")
    print(f"Near-Conflict (<4m): {summary['near_conflict_samples_lt_4m']} samples")
    print(f"AEB / Collisions:    {summary['aeb_active_samples']} / {summary['collision_samples']} samples")
    print(f"AI Safety Score:     {summary['ai_safety_score']} / 100")
    print("\nPer-Vehicle Speed Stats:")
    for vid, stats in summary["per_vehicle"].items():
        print(
            f"  - {vid:<12} samples={stats['samples']:<4} "
            f"avg={stats['avg_speed_mps']:.2f} m/s  max={stats['max_speed_mps']:.2f} m/s"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
