"""Comparison of real flights with the simulation, on made-up flights with a known answer (P4-B2)."""

from __future__ import annotations

import datetime as dt
import json
import math
from pathlib import Path

import numpy as np
import pytest

from tools.analysis import compare_tracks as cmp
from tools.igc.batch import REPO_ROOT, Flight
from tools.site_pipeline.terrain import TerrainProvider
from tools.thermals.climbs import detect_climbs
from tools.thermals.grid import HeightGrid
from tools.thermals.synthetic import SyntheticDay, TrueThermal, fly, write_igc

SITE = REPO_ROOT / "tests" / "fixtures" / "sites" / "romaniere-synthetic"
THERMAL = TrueThermal(-180.0, -80.0, 75.0, 3.2, 1350.0)
SOURCES = [{"east_m": THERMAL.x_m, "north_m": THERMAL.y_m}]


@pytest.fixture(scope="module")
def slope() -> HeightGrid:
    """An even slope of 27 degrees that falls to the south."""
    ys = np.arange(-2000.0, 2001.0, 20.0)
    return HeightGrid(-2000.0, -2000.0, 20.0, np.repeat((1000.0 + 0.5 * ys)[:, None], 201, axis=1))


def ridge_flight(number: int, gain_m: float, away_s: int = 0) -> Flight:
    """Six passes of 600 m, 60 m above the slope, then `away_s` seconds high above it."""
    one = np.linspace(-300.0, 300.0, 61)
    x = np.concatenate([one if i % 2 == 0 else one[::-1] for i in range(6)])
    z = 1060.0 + np.concatenate([gain_m * (i + np.linspace(0.0, 1.0, 61)) for i in range(6)])
    y = np.zeros(x.size)
    x = np.concatenate([x, np.full(away_s, -300.0) + 9.0 * np.arange(away_s)])
    z = np.concatenate([z, np.full(away_s, 1900.0)])
    y = np.concatenate([y, np.zeros(away_s)])
    day = dt.date(2026, 5, 1) + dt.timedelta(days=number)
    return Flight(number, 1, day, 40000.0 + np.arange(x.size), x, y, z)


def test_passes_along_the_relief(slope: HeightGrid) -> None:
    use = cmp.ridge_use(ridge_flight(1, 5.0, away_s=122), slope)
    assert len(use.pass_gain_m) == 6
    assert use.pass_gain_m == pytest.approx([5.0] * 6, abs=0.3)
    assert use.near_s / use.airborne_s == pytest.approx(366 / 488, abs=0.01)


def test_flat_ground_is_no_relief() -> None:
    flat = HeightGrid(-2000.0, -2000.0, 20.0, np.full((201, 201), 1000.0))
    use = cmp.ridge_use(ridge_flight(1, 5.0), flat)
    assert use.near_s == 0.0 and use.pass_gain_m == ()


def test_the_interval_draws_days_not_flights() -> None:
    same_day = [("2026-05-01", float(v)) for v in range(50)]
    alone = cmp.by_day(same_day, lambda v: float(np.mean(v)))
    assert alone["samples"] == 50 and alone["days"] == 1
    assert alone["low"] is None  # Fifty flights of one day are still one day
    days = [(f"2026-05-{d:02d}", 10.0 * d) for d in range(1, 9)]
    many = cmp.by_day(days, lambda v: float(np.mean(v)))
    assert many["low"] < many["value"] < many["high"]
    assert cmp.by_day(days, lambda v: float(np.mean(v))) == many


def test_comparable_winds() -> None:
    assert cmp.comparable((350.0, 4.0), (10.0, 5.0))
    assert not cmp.comparable((180.0, 4.0), (250.0, 4.0))
    assert not cmp.comparable((180.0, 2.0), (180.0, 8.0))
    assert cmp.comparable((180.0, 1.0), (300.0, 2.0))


def thermal_flights(heights: HeightGrid, days: int) -> list[Flight]:
    rng = np.random.default_rng(5)
    out = []
    for i in range(days):
        day = SyntheticDay(dt.date(2026, 4, 1) + dt.timedelta(days=i), 180.0, 2.0, 12.0)
        out.append(Flight(i + 1, i % 3 + 1, day.date, *fly(day, [THERMAL], [0], heights, rng)))
    return out


@pytest.fixture(scope="module")
def heights() -> HeightGrid:
    return HeightGrid.from_terrain(TerrainProvider.from_site_dir(SITE))


def test_climbs_are_counted_near_the_right_thermal_only(heights: HeightGrid) -> None:
    flights = thermal_flights(heights, 4)
    climbs = [c for f in flights for c in detect_climbs(f)]
    right = cmp.climb_places(flights, climbs, heights, SOURCES)
    wrong = cmp.climb_places(flights, climbs, heights, [{"east_m": 1500.0, "north_m": 1500.0}])
    assert right["share_near_a_thermal"]["value"] == 1.0
    assert right["share_by_chance"] < 0.6
    assert wrong["share_near_a_thermal"]["value"] == 0.0


def test_only_days_kept_aside_count(heights: HeightGrid) -> None:
    flights = thermal_flights(heights, 8)
    same = [(flights[0], (180.0, 2.0))]
    report = cmp.compare(flights, same, heights, SOURCES)
    assert report["coverage"]["flights"] == 8
    assert report["coverage"]["flights_kept_aside"] == 2
    assert report["coverage"]["comparable_flights"] == 2
    other = cmp.compare(flights, [(flights[0], (0.0, 2.0))], heights, SOURCES)
    assert other["coverage"]["comparable_flights"] == 0
    assert other["real_in_comparable_wind"]["climb_ms"]["value"] is None


def test_command_keeps_results_out_of_the_repository(
    heights: HeightGrid, tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    terrain = TerrainProvider.from_site_dir(SITE)
    rng = np.random.default_rng(1)
    for i, f in enumerate(thermal_flights(heights, 4)):
        track = np.array([f.utc_s, f.x_m, f.y_m, f.z_m])
        path = tmp_path / "tracks" / f"p{i}" / "secret.igc"
        write_igc(path, terrain.frame, f.date, track, rng, f"SECRET {i}")
    flight = thermal_flights(heights, 1)[0]
    header = {
        "schema": "windsim-flight-trace",
        "scenario": {
            "site": {"manifest": f"sites/{SITE.name}/manifest.json"},
            "simulation": {"tick_rate_hz": 100},
            "wind": {"type": "uniform", "from_deg": 180.0, "speed_ms": 2.0},
        },
    }
    rows = [
        {"kind": "sample", "tick": round((t - flight.utc_s[0]) * 100), "hash": "0"}
        | {"east_m": x, "north_m": y, "up_m": z}
        for t, x, y, z in zip(flight.utc_s, flight.x_m, flight.y_m, flight.z_m, strict=True)
    ]
    trace = tmp_path / "traces" / "trace-1.jsonl"
    trace.parent.mkdir()
    lines = [json.dumps(line) for line in [header, *rows]]
    trace.write_text("\n".join([*lines, '{"kind":"sam']), encoding="utf-8")

    common = ["--site", SITE.name, "--site-dir", str(SITE), "--tracks", str(tmp_path / "tracks")]
    with pytest.raises(ValueError, match="outside the repository"):
        cmp.main([*common, "--report", str(REPO_ROOT / "build" / "comparison.json")])
    target = tmp_path / "out" / "comparison.json"
    assert cmp.main([*common, "--traces", str(trace.parent), "--report", str(target)]) == 0
    report = json.loads(target.read_text(encoding="utf-8"))
    assert report["simulated"]["flights"] == 1
    assert math.isclose(
        report["simulated"]["climb_ms"]["value"], report["real"]["climb_ms"]["value"], rel_tol=0.4
    )
    assert "secret" not in (target.read_text(encoding="utf-8") + capsys.readouterr().out).lower()


@pytest.mark.parametrize("air", [{}, {"day": 7}])
def test_copies_are_not_independent_days(tmp_path: Path, air: dict) -> None:
    path = tmp_path / "trace.jsonl"
    header = {"schema": "windsim-flight-trace", "scenario": {}, "settings": {"air": air}}
    path.write_text(json.dumps(header))
    days = [cmp.read_trace(path, i)[0].date.isoformat() for i in range(1, 4)]
    result = cmp.by_day([(d, 1.0) for d in days], lambda v: float(np.mean(v)))
    assert result["days"] == 1 and result["low"] is None


def test_day_interval_requires_three_identified_days(tmp_path: Path) -> None:
    path = tmp_path / "trace.jsonl"
    groups = []
    for i, air in enumerate([{"day": 7}, {"day": 8}, {"day": 9}, {}]):
        header = {"schema": "windsim-flight-trace", "scenario": {}, "settings": {"air": air}}
        path.write_text(json.dumps(header))
        groups.append((cmp.read_trace(path, i)[0].date.isoformat(), 1.0))
    assert cmp.by_day(groups[:3], lambda v: float(np.mean(v)))["low"] == 1.0
    assert cmp.by_day(groups, lambda v: float(np.mean(v)))["low"] is None
