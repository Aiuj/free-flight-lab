"""The relief map of the start page (ADR-0025). Synthetic data only."""

import json

import numpy as np

from tools.site_pipeline import region
from tools.site_pipeline.site_def import load_site


def test_missing_height_sinks_without_a_step():
    height = np.full((200, 200), 1500.0)
    height[:, 120:] = -99999.0
    filled, distance = region.fill_missing_height(height, 200.0)
    assert np.all(filled[:, :120] == 1500.0)
    assert np.all(distance[:, :120] == 0.0)
    assert np.all(np.diff(filled[100, 119:]) <= 0.0)
    assert abs(filled[100, 120] - 1500.0) < 40.0
    assert filled[100, -1] < 500.0


def test_the_border_fades_to_the_sea():
    fade = region.border_fade(400, 1000.0)
    assert fade[0].max() == 0.0 and fade[:, -1].max() == 0.0
    assert fade[200, 200] == 1.0


def test_every_site_is_on_the_map():
    e0, n0, e1, n1 = region.BOUNDS_L93
    for path in (region.REPO_ROOT / "tools/site_pipeline/site_defs").glob("*.json"):
        east, north, _ = load_site(path.stem).frame.local_to_lambert93(0.0, 0.0)
        margin = min(east - e0, e1 - east, north - n0, n1 - north)
        assert margin > 30_000, f"{path.stem} is in the faded border"


def test_sources_are_recorded():
    manifest = json.loads(region.MANIFEST.read_text(encoding="utf-8"))
    assert {f["name"] for f in manifest["files"]} == {t.name for t in region.region_tiles()}
    assert all(len(f["sha256"]) == 64 for f in manifest["files"])
