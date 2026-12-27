"""Thermals from synthetic flights with a known answer, and from the terrain (P3T-A3, B1 to B4)."""

from __future__ import annotations

import datetime as dt
import json
import math
from pathlib import Path

import numpy as np
import pytest

from tools.igc.batch import (
    REPO_ROOT,
    Flight,
    import_folder,
    require_outside_repo,
    write_private_report,
)
from tools.site_pipeline.terrain import TerrainProvider
from tools.thermals.build import (
    prediction_report,
    report_markdown,
    site_sources,
    thermals_document,
)
from tools.thermals.climbs import detect_climbs
from tools.thermals.grid import HeightGrid
from tools.thermals.model import build_sources, publishable
from tools.thermals.potential import (
    DEFAULT_HEATING,
    GRID_M,
    potential_map,
    sun_vector,
    terrain_sources,
)
from tools.thermals.synthetic import SyntheticDay, TrueThermal, fly, write_igc

SITE = REPO_ROOT / "tests" / "fixtures" / "sites" / "romaniere-synthetic"
TRUE = [
    TrueThermal(-180.0, -80.0, 75.0, 3.2, 1350.0),
    TrueThermal(260.0, -120.0, 70.0, 2.6, 1250.0),
    TrueThermal(-300.0, -400.0, 85.0, 2.2, 1150.0),
]
ORDERS = [[0, 1], [0, 2], [1, 0], [2]]


@pytest.fixture(scope="module")
def terrain() -> TerrainProvider:
    return TerrainProvider.from_site_dir(SITE)


@pytest.fixture(scope="module")
def heights(terrain) -> HeightGrid:
    return HeightGrid.from_terrain(terrain)


@pytest.fixture(scope="module")
def track_folder(terrain, heights, tmp_path_factory) -> Path:
    """24 flights of 6 made-up pilots on 24 days."""
    folder = tmp_path_factory.mktemp("tracks")
    rng = np.random.default_rng(3)
    for i in range(24):
        day = SyntheticDay(
            dt.date(2026, 4, 1) + dt.timedelta(days=6 * i),
            180.0 + rng.uniform(-40.0, 40.0),
            rng.uniform(1.0, 3.5),
            rng.uniform(11.0, 15.0),
        )
        track = fly(day, TRUE, ORDERS[(i + i // 4) % 4], heights, rng)
        path = folder / f"pilot-{i % 6}" / f"flight-{i:02d}.igc"
        write_igc(path, terrain.frame, day.date, track, rng, f"MADE UP {i % 6}")
    return folder


@pytest.fixture(scope="module")
def analysed(track_folder, terrain, heights):
    result = import_folder(track_folder, terrain)
    climbs = [c for f in result.flights for c in detect_climbs(f)]
    return result, climbs, build_sources(result.flights, climbs, heights, 5.0)


def test_height_grid_matches_terrain(terrain, heights):
    for x, y in [(0.0, 0.0), (-555.0, 312.0), (1199.0, -1199.0), (104.8, -700.0)]:
        assert heights.height(x, y) == pytest.approx(terrain.height(x, y), abs=0.6)


def test_import_explains_every_reject(track_folder, terrain, tmp_path):
    folder = tmp_path / "in"
    good = sorted(track_folder.rglob("*.igc"))[0]
    text = good.read_text(encoding="utf-8")
    fixes = [line for line in text.splitlines() if line.startswith("B")]
    head = text[: text.index("\nB") + 1]
    files = {
        "a/good.igc": text,
        "a/copy.igc": text,
        # The same flight from a second device, two seconds late and with fewer points.
        "a/other-device.igc": head + "\n".join(fixes[10:-10]) + "\nG00\n",
        "b/empty.igc": "AXXX001\nHFDTE010626\n",
        "b/short.igc": head + "\n".join(fixes[:20]) + "\n",
        "b/no-date.igc": "AXXX001\n" + "\n".join(fixes) + "\n",
        "b/elsewhere.igc": head + "\n".join(f.replace("N00", "N04") for f in fixes) + "\n",
        "b/slow.igc": head + "\n".join(fixes[::10]) + "\n",
        "b/air-only.igc": head + "\n".join(fixes[200:600]) + "\n",
        "b/notes.txt": "not a track",
    }
    for name, body in files.items():
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(body, encoding="utf-8")
    result = import_folder(folder, terrain)
    reasons = {r["file"]: r["reason"] for r in result.rejected}
    assert reasons == {
        "a/good.igc": "same_file_twice",  # copy.igc comes first in the alphabet
        "a/other-device.igc": "same_flight_other_device",
        "b/air-only.igc": "altitude_not_verifiable",
        "b/elsewhere.igc": "outside_site",
        "b/empty.igc": "no_fixes",
        "b/no-date.igc": "no_date",
        "b/short.igc": "too_few_fixes",
        "b/slow.igc": "too_slow_logging",
    }
    assert result.summary()["files"] == 9
    assert result.summary()["flights"] == 1


def test_import_keeps_private_data_private(track_folder, terrain, tmp_path, capsys):
    result = import_folder(track_folder, terrain)
    assert result.summary() == {
        "files": 24,
        "flights": 24,
        "pilots": 6,
        "days": 24,
        "rejected": {},
    }
    shown = json.dumps(result.summary()) + repr(result.flights[0])
    assert "MADE UP" not in shown and "pilot-" not in shown and ".igc" not in shown
    with pytest.raises(ValueError, match="outside the repository"):
        write_private_report(result, REPO_ROOT / "build" / "report.json")
    with pytest.raises(ValueError):
        require_outside_repo(REPO_ROOT / "docs")
    assert write_private_report(result, tmp_path / "report.json").exists()
    assert capsys.readouterr().out == ""


def test_import_restores_true_altitude(analysed, heights):
    """The files carry offset altitudes. The landing gives the correction."""
    for flight in analysed[0].flights[:6]:
        end = heights.height(flight.x_m[-1], flight.y_m[-1])
        assert flight.z_m[-1] == pytest.approx(end, abs=2.0)


@pytest.mark.parametrize(("from_deg", "speed"), [(180.0, 1.0), (225.0, 2.0), (180.0, 3.0)])
def test_wind_and_climb_of_one_flight(heights, from_deg, speed):
    day = SyntheticDay(dt.date(2026, 6, 1), from_deg, speed, 12.0)
    track = fly(day, TRUE, [0], heights, np.random.default_rng(1))
    climbs = detect_climbs(Flight(1, 1, day.date, *track), turn_sink_ms=1.2)
    assert len(climbs) == 1
    climb = climbs[0]
    we, wn = day.wind
    assert math.hypot(climb.wind_e_ms - we, climb.wind_n_ms - wn) < 0.4
    assert climb.airspeed_ms == pytest.approx(9.5, abs=0.4)
    assert climb.turns > 10
    assert 0.6 * 3.2 < float(np.mean(climb.air_climb_ms)) < 3.2


def test_straight_flight_and_descending_turns_are_no_climb():
    t = np.arange(0.0, 600.0)
    glide = Flight(1, 1, dt.date(2026, 6, 1), t, 9.0 * t, 0.0 * t, 900.0 - 1.1 * t)
    assert detect_climbs(glide) == []
    a = 0.35 * t
    spiral = Flight(1, 1, dt.date(2026, 6, 1), t, 27 * np.cos(a), 27 * np.sin(a), 1500.0 - 1.3 * t)
    assert detect_climbs(spiral) == []


def test_two_thermals_are_not_joined(heights):
    day = SyntheticDay(dt.date(2026, 6, 1), 180.0, 2.0, 12.0)
    track = fly(day, TRUE, [1, 0], heights, np.random.default_rng(0))
    assert len(detect_climbs(Flight(1, 1, day.date, *track))) == 2


def test_known_thermals_are_recovered(analysed):
    _, _, sources = analysed
    found = publishable(sources)
    assert len(found) == len(TRUE)
    for truth in TRUE:
        near = min(
            found, key=lambda s: math.hypot(s["east_m"] - truth.x_m, s["north_m"] - truth.y_m)
        )
        gap = math.hypot(near["east_m"] - truth.x_m, near["north_m"] - truth.y_m)
        assert gap < 60.0
        assert near["strength_p50_ms"] == pytest.approx(truth.core_ms, rel=0.2)
        assert near["radius_m"] == pytest.approx(truth.radius_m, rel=0.25)
        assert near["top_alt_m"] < truth.top_m
        assert near["hours"][0] >= 10.0 and near["hours"][1] <= 17.0


def test_output_does_not_depend_on_order(track_folder, terrain, heights, analysed):
    result, climbs, sources = analysed
    again = build_sources(result.flights[::-1], climbs[::-1], heights, 5.0)
    assert json.dumps(again) == json.dumps(sources)


def test_few_pilots_are_never_published(analysed, heights):
    result, climbs, _ = analysed
    two = {f.flight for f in result.flights if f.pilot <= 2}
    flights = [f for f in result.flights if f.flight in two]
    sources = build_sources(flights, [c for c in climbs if c.flight in two], heights, 5.0)
    assert sources and publishable(sources) == []


def test_sun_position():
    e, n, u = sun_vector(43.7, 172, 12.0)
    assert abs(e) < 1e-9 and n < 0.0
    assert math.degrees(math.asin(u)) == pytest.approx(90.0 - 43.7 + 23.4, abs=0.2)
    assert sun_vector(43.7, 172, 9.0)[0] > 0.0 > sun_vector(43.7, 172, 15.0)[0]


def test_potential_prefers_the_sunny_slope():
    """An east-west ridge: its south face feeds the crest."""
    axis = np.arange(-1600.0, 1601.0, GRID_M)
    _, yy = np.meshgrid(axis, axis)
    ridge = 100.0 + 200.0 * np.exp(-((yy / 350.0) ** 2))
    grid = HeightGrid(-1600.0, -1600.0, GRID_M, ridge)
    heating = np.full(ridge.shape, DEFAULT_HEATING)
    pot = potential_map(grid, heating, 43.7, 3)
    middle = pot.potential[:, axis.size // 2]
    assert abs(axis[int(middle.argmax())]) <= 120.0
    south, north = np.searchsorted(axis, [-320.0, 320.0])
    assert middle[south] > middle[north]
    heating[:, : axis.size // 2] = 0.2
    half = potential_map(grid, heating, 43.7, 3).potential[axis.size // 2]
    assert half[axis.size // 4] < half[3 * axis.size // 4]


def test_site_file_marks_its_evidence(terrain, analysed):
    coarse = HeightGrid.from_terrain(terrain, GRID_M)
    pot = potential_map(coarse, np.full(coarse.z.shape, DEFAULT_HEATING), 43.7)
    observed = publishable(analysed[2])
    sources = site_sources(observed, pot)
    kinds = [s["confidence"] for s in sources]
    assert kinds.count("observed") == 3
    for s in sources:
        if s["confidence"] == "terrain":
            assert s["flights"] == 0 and s["pilots"] == 0
            for o in observed:
                gap = math.hypot(s["east_m"] - o["east_m"], s["north_m"] - o["north_m"])
                assert gap > 400.0
    assert 1 <= sum(s["main"] for s in sources) <= 5
    doc = thermals_document("x", sources, 24)
    assert doc["status"] == "estimate" and doc["provenance"]["observed_sources"] == 3
    # Without flights nothing may look observed.
    alone = site_sources([], pot)
    assert {s["confidence"] for s in alone} <= {"terrain"}
    assert terrain_sources(pot, []) == terrain_sources(pot, [])


def test_prediction_report_on_days_kept_aside(terrain, heights, analysed):
    result, climbs, _ = analysed
    coarse = HeightGrid.from_terrain(terrain, GRID_M)
    pot = potential_map(coarse, np.full(coarse.z.shape, DEFAULT_HEATING), 43.7)
    report = prediction_report(result.flights, climbs, heights, pot, 5.0)
    assert report["days_kept_aside"] == 6
    seen = report["all_places"]
    assert seen["hits"] + seen["misses"] == report["climbs_tested"] > 4
    assert seen["hits"] / report["climbs_tested"] > 0.8 > seen["by_chance"]
    text = report_markdown("x", report)
    assert "6 days were kept aside" in text and "MADE UP" not in text
