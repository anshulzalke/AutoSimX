"""AutoSimX AI analysis engine implementing all 7 non-blocking AI capabilities."""

from __future__ import annotations

import math
import os
from typing import Any, Dict, List

from .models import ObstacleClassifier

try:
    import httpx
    HTTPX_AVAILABLE = True
except ImportError:  # pragma: no cover
    HTTPX_AVAILABLE = False


class AutoSimXAIEngine:
    def __init__(self) -> None:
        self.classifier = ObstacleClassifier()

    def analyze_snapshot(self, snapshot: Dict[str, Any]) -> Dict[str, Any]:
        env = snapshot.get("environment", {}) or {}
        egos = snapshot.get("egos", []) or []
        traffic = snapshot.get("traffic_vehicles", []) or []
        obstacles = snapshot.get("static_obstacles", []) or []
        telemetry = snapshot.get("vehicle_telemetry", {}) or {}

        # 3. Terrain Classification
        terrain_info = self.classify_terrain(env)

        # 1. Obstacle Classification
        classified_obstacles: List[Dict[str, Any]] = []
        for obs in obstacles:
            pred = self.classifier.predict(
                length_m=float(obs.get("length_m", 2.0)),
                width_m=float(obs.get("width_m", 1.8)),
                speed_mps=0.0,
                hint=str(obs.get("type", "")),
            )
            classified_obstacles.append({
                "id": obs.get("id", 0),
                "label": obs.get("label", pred.label),
                "predicted_class": pred.label.title(),
                "confidence": pred.confidence,
                "model_used": pred.model_used,
                "x_m": float(obs.get("x_m", 0.0)),
                "y_m": float(obs.get("y_m", 0.0)),
            })

        # 2. Predictive Collision Risk Estimation (TTC & Risk Score 0-100%)
        risk_report = self.estimate_collision_risk(egos, traffic, classified_obstacles)

        # 4. Intelligent Route Planning Cost Weights
        route_weights = self.compute_route_weights(terrain_info, risk_report)

        # 5. AI Speed Optimization
        primary_ego = egos[0] if egos else {"id": "Ego-1", "speed_mps": 0.0}
        speed_opt = self.optimize_speed(primary_ego, terrain_info, risk_report, telemetry)

        # 6. Autonomous Decision Engine
        decision = self.make_decision(primary_ego, terrain_info, risk_report, speed_opt)

        return {
            "sim_time_s": snapshot.get("sim_time_s", 0.0),
            "terrain_classification": terrain_info,
            "classified_obstacles": classified_obstacles,
            "collision_risk": risk_report,
            "route_cost_weights": route_weights,
            "speed_optimization": speed_opt,
            "decision": decision,
        }

    @staticmethod
    def classify_terrain(env: Dict[str, Any]) -> Dict[str, Any]:
        terrain_raw = str(env.get("terrain", "normal_road")).lower()
        weather_raw = str(env.get("weather", "clear")).lower()
        rolling = float(env.get("rolling_resistance_multiplier", 1.0))
        friction = float(env.get("friction_multiplier", 1.0))
        visibility = float(env.get("visibility_m", 120.0))

        if visibility < 30.0 or weather_raw in ("fog", "rain"):
            surface = "Low Visibility / Wet"
            confidence = 0.93
        elif "agricultural" in terrain_raw or rolling >= 2.5:
            surface = "Agricultural Field"
            confidence = 0.96
        elif "rough" in terrain_raw or friction < 0.78:
            surface = "Rough Terrain"
            confidence = 0.92
        else:
            surface = "Normal Road"
            confidence = 0.97

        return {
            "surface_class": surface,
            "confidence": confidence,
            "friction": round(friction, 2),
            "rolling_resistance": round(rolling, 2),
            "visibility_m": round(visibility, 1),
        }

    @staticmethod
    def estimate_collision_risk(
        egos: List[Dict[str, Any]],
        traffic: List[Dict[str, Any]],
        obstacles: List[Dict[str, Any]],
    ) -> Dict[str, Any]:
        if not egos:
            return {"risk_pct": 0.0, "min_ttc_s": None, "nearest_distance_m": 100.0, "nearest_object": "None", "level": "LOW"}

        ego = egos[0]
        ex, ey = float(ego.get("x_m", 0.0)), float(ego.get("y_m", 0.0))
        eh = float(ego.get("heading_rad", 0.0))
        es = max(0.0, float(ego.get("speed_mps", 0.0)))
        fx, fy = math.cos(eh), math.sin(eh)

        best_dist = 999.0
        best_ttc = None
        best_obj = "None"
        best_ahead = False

        candidates = []
        for obs in obstacles:
            candidates.append((obs["predicted_class"], float(obs["x_m"]), float(obs["y_m"]), 0.0))
        for tv in traffic:
            candidates.append((str(tv.get("id", "Vehicle")), float(tv.get("x_m", 0.0)), float(tv.get("y_m", 0.0)), float(tv.get("speed_mps", 0.0))))

        for name, ox, oy, _os in candidates:
            dx, dy = ox - ex, oy - ey
            dist = math.hypot(dx, dy)
            forward_proj = dx * fx + dy * fy
            lateral_dist = abs(-dx * fy + dy * fx)
            is_ahead = forward_proj > 0.0 and lateral_dist < 4.5

            if dist < best_dist:
                best_dist = dist
                best_obj = name
                best_ahead = is_ahead
            if is_ahead and es > 0.2:
                ttc = dist / es
                if best_ttc is None or ttc < best_ttc:
                    best_ttc = ttc
                    best_obj = name
                    best_dist = dist
                    best_ahead = True

        # Normalized risk 0-100%
        risk = 0.0
        if best_ahead and best_dist < 25.0:
            risk = max(risk, 100.0 * (1.0 - max(0.0, best_dist - 3.0) / 22.0))
        elif best_dist < 10.0:
            risk = max(risk, 55.0 * (1.0 - best_dist / 10.0))

        if best_ttc is not None and best_ttc < 6.0:
            risk = max(risk, min(100.0, 100.0 * (1.0 - best_ttc / 6.0)))

        risk = round(min(100.0, max(0.0, risk)), 1)
        level = "CRITICAL" if risk >= 75 else "HIGH" if risk >= 50 else "MODERATE" if risk >= 25 else "LOW"

        return {
            "risk_pct": risk,
            "min_ttc_s": round(best_ttc, 2) if best_ttc is not None else None,
            "nearest_distance_m": round(best_dist, 2) if best_dist < 900 else 100.0,
            "nearest_object": best_obj,
            "object_ahead": best_ahead,
            "level": level,
        }

    @staticmethod
    def compute_route_weights(terrain_info: Dict[str, Any], risk_report: Dict[str, Any]) -> Dict[str, Any]:
        terrain_penalty = max(1.0, float(terrain_info.get("rolling_resistance", 1.0)) * 0.65)
        risk_penalty = 1.0 + (float(risk_report.get("risk_pct", 0.0)) / 25.0)
        return {
            "astar_cost_multiplier": round(terrain_penalty * risk_penalty, 2),
            "dijkstra_cost_multiplier": round(terrain_penalty * risk_penalty, 2),
            "reroute_recommended": float(risk_report.get("risk_pct", 0.0)) >= 45.0,
        }

    @staticmethod
    def optimize_speed(
        ego: Dict[str, Any],
        terrain_info: Dict[str, Any],
        risk_report: Dict[str, Any],
        telemetry: Dict[str, Any],
    ) -> Dict[str, Any]:
        surface = terrain_info.get("surface_class", "Normal Road")
        base_speed = 9.5 if surface == "Normal Road" else 5.8 if surface == "Agricultural Field" else 4.6
        if "Wet" in surface or "Low Visibility" in surface:
            base_speed = min(base_speed, 4.2)

        risk_pct = float(risk_report.get("risk_pct", 0.0))
        if risk_pct >= 75:
            target = 0.0
        elif risk_pct >= 50:
            target = base_speed * 0.35
        elif risk_pct >= 25:
            target = base_speed * 0.65
        else:
            target = base_speed

        fuel_pct = float(telemetry.get("fuel_percent", 100.0))
        if fuel_pct < 25.0:
            target *= 0.85

        return {
            "optimal_speed_mps": round(target, 2),
            "current_speed_mps": round(float(ego.get("speed_mps", 0.0)), 2),
            "eco_mode_active": fuel_pct < 25.0 or surface != "Normal Road",
        }

    @staticmethod
    def make_decision(
        ego: Dict[str, Any],
        terrain_info: Dict[str, Any],
        risk_report: Dict[str, Any],
        speed_opt: Dict[str, Any],
    ) -> Dict[str, Any]:
        risk = float(risk_report.get("risk_pct", 0.0))
        dist = float(risk_report.get("nearest_distance_m", 100.0))
        ttc = risk_report.get("min_ttc_s")
        obj = risk_report.get("nearest_object", "obstacle")
        ahead = bool(risk_report.get("object_ahead", False))

        if risk >= 75.0 or (ahead and dist < 5.0):
            action = "EMERGENCY_BRAKE"
            ttc_str = f", TTC {ttc:.1f}s" if ttc is not None else ""
            reason = f"{obj} detected {dist:.1f}m ahead{ttc_str} — emergency braking engaged."
        elif risk >= 45.0:
            action = "REROUTE"
            reason = f"Elevated collision risk ({risk:.0f}%) from {obj} at {dist:.1f}m — recalculating A* path."
        elif risk >= 22.0 or speed_opt["optimal_speed_mps"] < speed_opt["current_speed_mps"] - 1.2:
            action = "YIELD"
            reason = f"Slowing to {speed_opt['optimal_speed_mps']:.1f} m/s for {obj} / {terrain_info['surface_class']}."
        else:
            action = "PROCEED"
            reason = f"Clear corridor on {terrain_info['surface_class']} — tracking optimal speed {speed_opt['optimal_speed_mps']:.1f} m/s."

        return {
            "action": action,
            "reason": reason,
            "target_vehicle": ego.get("id", "Ego-1"),
        }

    async def explain_event(self, snapshot: Dict[str, Any], analysis: Dict[str, Any], question: str = "") -> Dict[str, Any]:
        """Generates a plain-English explanation via LLM API if configured, else smart offline fallback."""
        api_key = os.getenv("OPENAI_API_KEY", "").strip()
        decision = analysis["decision"]
        risk = analysis["collision_risk"]
        terrain = analysis["terrain_classification"]
        speed_opt = analysis["speed_optimization"]

        if api_key and HTTPX_AVAILABLE:
            prompt = (
                f"You are AutoSimX AI Copilot. In 2 concise engineering sentences, explain the live vehicle state.\n"
                f"Vehicle: {decision['target_vehicle']}, Action: {decision['action']}, Reason: {decision['reason']}\n"
                f"Surface: {terrain['surface_class']} (friction {terrain['friction']}), "
                f"Risk: {risk['risk_pct']}%, TTC: {risk['min_ttc_s']}s, "
                f"Optimal Speed: {speed_opt['optimal_speed_mps']} m/s.\n"
                f"User question: {question or 'Why did the vehicle make this decision?'}"
            )
            try:
                async with httpx.AsyncClient(timeout=6.0) as client:
                    resp = await client.post(
                        "https://api.openai.com/v1/chat/completions",
                        headers={"Authorization": f"Bearer {api_key}"},
                        json={
                            "model": os.getenv("OPENAI_MODEL", "gpt-4o-mini"),
                            "messages": [{"role": "user", "content": prompt}],
                            "max_tokens": 120,
                        },
                    )
                    if resp.status_code == 200:
                        text = resp.json()["choices"][0]["message"]["content"].strip()
                        return {"explanation": text, "source": "openai_llm"}
            except Exception:
                pass  # graceful fallback below

        ttc_clause = f" Estimated Time-to-Collision (TTC) is {risk['min_ttc_s']:.2f} s." if risk.get("min_ttc_s") is not None else ""
        explanation = (
            f"{decision['target_vehicle']} selected {decision['action']} on {terrain['surface_class']} "
            f"(surface confidence {terrain['confidence']*100:.0f}%, friction {terrain['friction']}). "
            f"{decision['reason']}{ttc_clause} "
            f"Recommended target speed is {speed_opt['optimal_speed_mps']:.1f} m/s with live collision risk at {risk['risk_pct']:.0f}%."
        )
        return {"explanation": explanation, "source": "structured_ai_engine"}
