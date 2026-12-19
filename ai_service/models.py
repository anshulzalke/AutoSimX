"""Scikit-Learn lightweight obstacle classifier with deterministic fallback."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Tuple

try:
    import numpy as np
    from sklearn.ensemble import RandomForestClassifier
    SKLEARN_AVAILABLE = True
except ImportError:  # pragma: no cover
    SKLEARN_AVAILABLE = False


CLASSES = ["rock", "tree", "pedestrian", "roadblock", "vehicle"]


@dataclass
class ObstaclePrediction:
    label: str
    confidence: float
    model_used: str


class ObstacleClassifier:
    """Classifies detected obstacles from geometry/kinematics features."""

    def __init__(self) -> None:
        self._clf = None
        if SKLEARN_AVAILABLE:
            self._train_synthetic_model()

    def _train_synthetic_model(self) -> None:
        rng = np.random.default_rng(42)
        features = []
        labels = []

        # Features: [length_m, width_m, aspect_ratio, area_m2, speed_mps]
        specs = {
            "rock":       (1.9, 1.7, 0.0, 0.35),
            "tree":       (2.3, 2.3, 0.0, 0.40),
            "pedestrian": (0.7, 0.7, 1.3, 0.18),
            "roadblock":  (3.4, 1.3, 0.0, 0.35),
            "vehicle":    (4.4, 1.9, 6.0, 0.45),
        }

        for cls_idx, cls_name in enumerate(CLASSES):
            l_mu, w_mu, s_mu, spread = specs[cls_name]
            for _ in range(80):
                length = max(0.3, float(rng.normal(l_mu, spread)))
                width = max(0.3, float(rng.normal(w_mu, spread * 0.8)))
                speed = max(0.0, float(rng.normal(s_mu, 0.4 if s_mu == 0 else 2.0)))
                if s_mu == 0:
                    speed = 0.0
                features.append([length, width, length / max(width, 0.1), length * width, speed])
                labels.append(cls_idx)

        clf = RandomForestClassifier(n_estimators=40, max_depth=6, random_state=42)
        clf.fit(np.array(features), np.array(labels))
        self._clf = clf

    def predict(self, length_m: float, width_m: float, speed_mps: float = 0.0, hint: str = "") -> ObstaclePrediction:
        hint_clean = (hint or "").strip().lower()
        if self._clf is None:
            return self._fallback_rule(length_m, width_m, speed_mps, hint_clean)

        aspect = length_m / max(width_m, 0.1)
        area = length_m * width_m
        x = np.array([[length_m, width_m, aspect, area, abs(speed_mps)]])
        probs = self._clf.predict_proba(x)[0]
        best_idx = int(np.argmax(probs))
        pred_label = CLASSES[best_idx]
        conf = float(probs[best_idx])

        # Blend slight semantic prior if the simulator already tagged a matching type
        if hint_clean in CLASSES:
            hint_idx = CLASSES.index(hint_clean)
            if float(probs[hint_idx]) >= 0.18:
                pred_label = hint_clean
                conf = max(conf, min(0.98, 0.55 + float(probs[hint_idx]) * 0.45))

        return ObstaclePrediction(
            label=pred_label,
            confidence=round(min(0.99, max(0.51, conf)), 3),
            model_used="sklearn_random_forest"
        )

    @staticmethod
    def _fallback_rule(length_m: float, width_m: float, speed_mps: float, hint: str) -> ObstaclePrediction:
        if hint in CLASSES:
            return ObstaclePrediction(hint, 0.91, "deterministic_fallback")
        if abs(speed_mps) > 0.8:
            return ObstaclePrediction("vehicle", 0.92, "deterministic_fallback")
        if length_m < 1.1 and width_m < 1.1:
            return ObstaclePrediction("pedestrian", 0.88, "deterministic_fallback")
        if length_m >= 2.8 and width_m <= 1.8:
            return ObstaclePrediction("roadblock", 0.90, "deterministic_fallback")
        if length_m * width_m >= 4.2:
            return ObstaclePrediction("tree", 0.86, "deterministic_fallback")
        return ObstaclePrediction("rock", 0.85, "deterministic_fallback")
