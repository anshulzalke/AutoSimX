"""FastAPI microservice exposing AutoSimX AI capabilities without blocking the 50 Hz C++ loop."""

from __future__ import annotations

from typing import Any, Dict, Optional

from fastapi import FastAPI
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel

from .engine import AutoSimXAIEngine

app = FastAPI(title="AutoSimX AI Service", version="1.0.0")
app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_credentials=True,
    allow_methods=["*"],
    allow_headers=["*"],
)

ai_engine = AutoSimXAIEngine()


class AnalyzeRequest(BaseModel):
    snapshot: Dict[str, Any]


class ExplainRequest(BaseModel):
    snapshot: Dict[str, Any]
    question: Optional[str] = ""


@app.get("/api/ai/health")
def health() -> Dict[str, Any]:
    return {
        "status": "ok",
        "service": "autosimx_ai_fastapi",
        "classifier": "sklearn_random_forest" if ai_engine.classifier._clf is not None else "deterministic_fallback",
    }


@app.post("/api/ai/analyze")
def analyze(req: AnalyzeRequest) -> Dict[str, Any]:
    return ai_engine.analyze_snapshot(req.snapshot)


@app.post("/api/ai/explain")
async def explain(req: ExplainRequest) -> Dict[str, Any]:
    analysis = ai_engine.analyze_snapshot(req.snapshot)
    exp = await ai_engine.explain_event(req.snapshot, analysis, req.question or "")
    return {
        "analysis": analysis,
        "explanation": exp["explanation"],
        "source": exp["source"],
    }
