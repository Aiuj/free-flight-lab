"""End-to-end smoke test for the Phase 0 runnable demo (tools.analysis.demo)."""

from __future__ import annotations

import json
from pathlib import Path

from tools.analysis.demo import run_demo


def test_phase0_demo_end_to_end(tmp_path: Path) -> None:
    out_dir = tmp_path / "demo_out"
    summary = run_demo(out_dir=out_dir)

    expected_files = [
        "glide_trace.csv",
        "glide_recording.jsonl",
        "terrain_and_tracks.png",
        "altitude_profile.png",
        "ridge_wind_transect.png",
        "demo_summary.json",
    ]
    for fname in expected_files:
        p = out_dir / fname
        assert p.exists(), f"Missing demo output: {fname}"
        assert p.stat().st_size > 0, f"Empty demo output: {fname}"

    assert summary["replay_verification"]["passed"] is True
    assert summary["replay_verification"]["checkpoints_verified"] >= 1
    assert summary["still_air_glide"]["touchdown"] is True
    assert summary["still_air_glide"]["status"] == "estimate"
    assert summary["ridge_soaring_pass"]["status"] == "estimate"
    assert summary["wind_generator"] == "synthetic"
    assert summary["ridge_wind_transect"]["windward_max_w_20m_ms"] > 0.5
    assert summary["ridge_soaring_pass"]["altitude_gain_m_estimate"] > 0.0

    # Summary JSON round-trips cleanly
    loaded = json.loads((out_dir / "demo_summary.json").read_text(encoding="utf-8"))
    assert loaded["replay_verification"]["passed"] is True
