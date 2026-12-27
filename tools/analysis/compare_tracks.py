"""Compare real flights of a site with the simulation (P4-B2, design B2 item 5).

Usage:
    uv run python -m tools.analysis.compare_tracks --site annecy-planfait [--traces <folder>]

Real flights come from `%WINDSIM_PRIVATE%/tracks/<site>/`, simulated ones from the traces of the
game (`Saved/WindSim/traces`). Only days kept aside from the thermal map are counted, the same ones
as in `tools.thermals.build`. The result is written to `%WINDSIM_PRIVATE%/reports/<site>/`, and
only counts are printed.

What it compares: time spent near the relief, height won or lost per pass along it, and where
climbs start compared with the thermal file of the site. What it cannot show: the polar of the wing,
the inputs of the pilot or the exact wind. Ground speed holds the wind, and a climb is air plus sink.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import math
from collections.abc import Callable, Sequence
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from tools.igc.batch import Flight, import_folder, private_root, require_outside_repo
from tools.site_pipeline.site_def import DEFAULT_SITE_ID, SITES_DIR
from tools.site_pipeline.terrain import TerrainProvider
from tools.thermals.build import HIT_RADIUS_M, HOLD_OUT_EVERY
from tools.thermals.climbs import Climb, detect_climbs
from tools.thermals.grid import HeightGrid
from tools.thermals.model import rebuild_columns

# What counts as flying along the relief (estimates).
NEAR_GROUND_M = 120.0
AIRBORNE_M = 8.0
MIN_SLOPE_DEG = 15.0
MIN_PASS_S = 20.0
MIN_PASS_M = 150.0
# Two flights are comparable when their winds are this close.
WIND_ANGLE_DEG = 30.0
WIND_SPEED_MS = 3.0
MIN_DAYS = 3  # Fewer days than this give no interval
DRAWS = 2000


@dataclass(frozen=True)
class RidgeUse:
    flight: int
    day: str
    airborne_s: float
    near_s: float
    pass_gain_m: tuple[float, ...]


def _slope_deg(heights: HeightGrid, x: np.ndarray, y: np.ndarray) -> np.ndarray:
    d = 40.0
    east = (heights.height(x + d, y) - heights.height(x - d, y)) / (2.0 * d)
    north = (heights.height(x, y + d) - heights.height(x, y - d)) / (2.0 * d)
    return np.degrees(np.arctan(np.hypot(east, north)))


def ridge_use(flight: Flight, heights: HeightGrid, climbs: Sequence[Climb] = ()) -> RidgeUse:
    """Time near the relief and height change of each pass along it. Thermal circles are left out."""
    near_s = airborne_s = 0.0
    gains: list[float] = []
    gaps = np.flatnonzero(np.diff(flight.utc_s) > 10.0) + 1
    for part in np.split(np.arange(flight.utc_s.size), gaps):
        raw = flight.utc_s[part]
        if raw[-1] - raw[0] < MIN_PASS_S:
            continue
        t = np.arange(math.ceil(raw[0]), math.floor(raw[-1]) + 1.0)
        x, y, z = (np.interp(t, raw, v[part]) for v in (flight.x_m, flight.y_m, flight.z_m))
        above = z - heights.height(x, y)
        flying = above > AIRBORNE_M
        near = flying & (above < NEAR_GROUND_M) & (_slope_deg(heights, x, y) >= MIN_SLOPE_DEG)
        for c in climbs:
            near &= (t < c.t[0]) | (t > c.t[-1])
        airborne_s += float(flying.sum())
        near_s += float(near.sum())
        edges = np.flatnonzero(np.diff(np.concatenate([[False], near, [False]]).astype(int)))
        for a, b in zip(edges[::2], edges[1::2], strict=True):
            gains += _passes(x[a:b], y[a:b], z[a:b])
    return RidgeUse(flight.flight, flight.date.isoformat(), airborne_s, near_s, tuple(gains))


def _passes(x: np.ndarray, y: np.ndarray, z: np.ndarray) -> list[float]:
    """Height change of each stretch between two turns back, along the main line of the stretch."""
    if x.size < MIN_PASS_S:
        return []
    points = np.column_stack([x - x.mean(), y - y.mean()])
    along = points @ np.linalg.svd(points, full_matrices=False)[2][0]
    # Turning points: the furthest place before coming back by more than half a pass.
    turns, best, sense = [0], 0, 0
    for i in range(1, along.size):
        move = along[i] - along[best]
        if sense == 0:
            if abs(move) > 0.5 * MIN_PASS_M:
                sense = 1 if move > 0 else -1
                best = i
        elif move * sense > 0:
            best = i
        elif -move * sense > 0.5 * MIN_PASS_M:
            turns.append(best)
            best, sense = i, -sense
    turns.append(best if sense else along.size - 1)
    return [
        float(z[b] - z[a])
        for a, b in zip(turns, turns[1:], strict=False)
        if b - a >= MIN_PASS_S and abs(along[b] - along[a]) >= MIN_PASS_M
    ]


def read_trace(path: Path, number: int) -> tuple[Flight, tuple[float, float] | None, str]:
    """(flight, wind as direction and speed, site) of a trace of the game."""
    rows: list[tuple[float, float, float, float]] = []
    lines = path.read_text(encoding="utf-8").splitlines()
    header = json.loads(lines[0])
    if header.get("schema") != "windsim-flight-trace":
        raise ValueError(f"{path.name} is not a flight trace")
    scenario = header["scenario"]
    rate = float(scenario.get("simulation", {}).get("tick_rate_hz", 1000))
    wind = scenario.get("wind", {})
    for line in lines[1:]:
        try:
            event = json.loads(line)
        except json.JSONDecodeError:
            continue  # Cut by the end of the program
        if event["kind"] == "wind":
            wind = event["wind"]
        elif event["kind"] == "sample":
            rows.append((event["tick"] / rate, event["east_m"], event["north_m"], event["up_m"]))
    t, x, y, z = np.array(rows, dtype=float).reshape(-1, 4).T
    known = "from_deg" in wind and "speed_ms" in wind
    # Flight needs a date. The game identifies a simulated day by its seed (1..999).
    # Repeated flights of the same day must stay in the same bootstrap group.
    seed = header.get("settings", {}).get("air", {}).get("day")
    day = dt.date.min
    if type(seed) is int and 1 <= seed <= 999:
        day = dt.date(2000, 1, 1) + dt.timedelta(days=seed)
    flight = Flight(number, 0, day, t, x, y, z)
    site = str(scenario.get("site", {}).get("manifest", ""))
    return flight, (float(wind["from_deg"]), float(wind["speed_ms"])) if known else None, site


def flight_wind(climbs: Sequence[Climb]) -> tuple[float, float] | None:
    if not climbs:
        return None
    e = float(np.median([c.wind_e_ms for c in climbs]))
    n = float(np.median([c.wind_n_ms for c in climbs]))
    return math.degrees(math.atan2(-e, -n)) % 360.0, math.hypot(e, n)


def comparable(a: tuple[float, float], b: tuple[float, float]) -> bool:
    turn = abs((a[0] - b[0] + 180.0) % 360.0 - 180.0)
    calm = min(a[1], b[1]) < 1.5  # The direction of a light wind means nothing
    return abs(a[1] - b[1]) <= WIND_SPEED_MS and (calm or turn <= WIND_ANGLE_DEG)


def by_day(
    values: Sequence[tuple[str, float]], statistic: Callable[[np.ndarray], float]
) -> dict[str, object]:
    """Value with a 90 % interval. Whole days are drawn, because flights of one day are alike."""
    days: dict[str, list[float]] = {}
    for day, value in values:
        days.setdefault(day, []).append(value)
    if not values:
        return {"value": None, "low": None, "high": None, "samples": 0, "days": 0}
    out: dict[str, object] = {
        "value": round(statistic(np.array([v for _, v in values])), 3),
        "low": None,
        "high": None,
        "samples": len(values),
        "days": len(days),
    }
    if len(days) >= MIN_DAYS and dt.date.min.isoformat() not in days:
        rng = np.random.default_rng(20261226)
        groups = [np.array(days[d]) for d in sorted(days)]
        drawn = [
            statistic(
                np.concatenate([groups[i] for i in rng.integers(0, len(groups), len(groups))])
            )
            for _ in range(DRAWS)
        ]
        low, high = np.quantile(drawn, [0.05, 0.95])
        out |= {"low": round(float(low), 3), "high": round(float(high), 3)}
    return out


def flight_metrics(
    flights: Sequence[Flight], climbs: dict[int, list[Climb]], heights: HeightGrid
) -> dict[str, object]:
    uses = [ridge_use(f, heights, climbs[f.flight]) for f in flights]
    shares = [(u.day, u.near_s / u.airborne_s) for u in uses if u.airborne_s > 0.0]
    gains = [(u.day, g) for u in uses for g in u.pass_gain_m]
    speeds = [(f.date.isoformat(), c.mean_climb_ms) for f in flights for c in climbs[f.flight]]
    return {
        "flights": len(flights),
        "share_of_time_near_relief": by_day(shares, lambda v: float(np.mean(v))),
        "height_change_per_pass_m": by_day(gains, lambda v: float(np.median(v))),
        "climb_ms": by_day(speeds, lambda v: float(np.median(v))),
    }


def climb_places(
    flights: Sequence[Flight],
    climbs: Sequence[Climb],
    heights: HeightGrid,
    sources: Sequence[dict],
) -> dict[str, object]:
    """Climbs that start near a thermal of the site file, and what luck alone would give."""
    places = np.array([[s["east_m"], s["north_m"]] for s in sources]).reshape(-1, 2)

    def near(x: float, y: float) -> float:
        if not len(places):
            return 0.0
        return float(np.hypot(places[:, 0] - x, places[:, 1] - y).min() <= HIT_RADIUS_M)

    hits = [
        (c.climb.date, near(c.trigger_x, c.trigger_y)) for c in rebuild_columns(climbs, heights)
    ]
    cells = sorted(
        {(int(a // 100), int(b // 100)) for f in flights for a, b in zip(f.x_m, f.y_m, strict=True)}
    )
    luck = [near(a * 100.0 + 50.0, b * 100.0 + 50.0) for a, b in cells]
    return {
        "hit_radius_m": HIT_RADIUS_M,
        "thermals_in_site_file": len(sources),
        "share_near_a_thermal": by_day(hits, lambda v: float(np.mean(v))),
        "share_by_chance": round(float(np.mean(luck)), 3) if luck else None,
    }


def held_out(flights: Sequence[Flight]) -> list[Flight]:
    days = sorted({f.date.isoformat() for f in flights})
    held = set(days[HOLD_OUT_EVERY - 1 :: HOLD_OUT_EVERY])
    return [f for f in flights if f.date.isoformat() in held]


def compare(
    flights: Sequence[Flight],
    simulated: Sequence[tuple[Flight, tuple[float, float] | None]],
    heights: HeightGrid,
    sources: Sequence[dict],
) -> dict[str, object]:
    kept = held_out(flights)
    climbs = {f.flight: detect_climbs(f) for f in kept}
    report: dict[str, object] = {
        "status": "estimate",
        "coverage": {
            "flights": len(flights),
            "pilots": len({f.pilot for f in flights}),
            "days": len({f.date for f in flights}),
            "days_kept_aside": len({f.date for f in kept}),
            "flights_kept_aside": len(kept),
        },
        "real": flight_metrics(kept, climbs, heights),
        "climb_places": climb_places(
            kept, [c for f in kept for c in climbs[f.flight]], heights, sources
        ),
        "limits": "Ground speed holds the wind. A climb is air plus wing sink. This gives no "
        "polar, no pilot inputs and no exact wind. An interval needs "
        f"{MIN_DAYS} days or more. Simulated flights are grouped by day seed. "
        "No interval is given if a contributing trace has no known day.",
    }
    if simulated:
        sim_climbs = {f.flight: detect_climbs(f) for f, _ in simulated}
        winds = [w for w in (w or flight_wind(sim_climbs[f.flight]) for f, w in simulated) if w]
        known = {f.flight: flight_wind(climbs[f.flight]) for f in kept}
        alike = [f for f in kept if (w := known[f.flight]) and any(comparable(w, s) for s in winds)]
        report["simulated"] = flight_metrics([f for f, _ in simulated], sim_climbs, heights)
        report["real_in_comparable_wind"] = flight_metrics(alike, climbs, heights)
        report["coverage"] |= {  # type: ignore[operator]
            "simulated_flights": len(simulated),
            "comparable_flights": len(alike),
            "flights_without_known_wind": sum(w is None for w in known.values()),
        }
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Compare real flights with the simulation")
    parser.add_argument("--site", default=DEFAULT_SITE_ID)
    parser.add_argument("--site-dir", type=Path, help="Site package, default sites/<site>")
    parser.add_argument("--tracks", type=Path, help="Default %%WINDSIM_PRIVATE%%/tracks/<site>")
    parser.add_argument("--traces", type=Path, help="Folder with traces of the game")
    parser.add_argument("--report", type=Path, help="Default in %%WINDSIM_PRIVATE%%/reports/<site>")
    args = parser.parse_args(argv)
    folder = args.tracks or private_root() / "tracks" / args.site
    if not folder.is_dir():
        print(f"No track folder for {args.site}. Create tracks\\{args.site} in WINDSIM_PRIVATE.")
        return 1
    target = require_outside_repo(
        args.report or private_root() / "reports" / args.site / "comparison.json"
    )
    site_dir = args.site_dir or SITES_DIR / args.site
    terrain = TerrainProvider.from_site_dir(site_dir)
    simulated = []
    for i, path in enumerate(sorted(args.traces.rglob("*.jsonl")) if args.traces else []):
        flight, wind, site = read_trace(path, i + 1)
        if args.site in site and flight.utc_s.size >= MIN_PASS_S:
            simulated.append((flight, wind))
    thermals = site_dir / "thermal/thermals.json"
    sources = (
        json.loads(thermals.read_text(encoding="utf-8"))["sources"] if thermals.exists() else []
    )
    flights = import_folder(folder, terrain).flights
    report = compare(flights, simulated, HeightGrid.from_terrain(terrain, 20.0), sources)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report["coverage"], indent=2))
    print("The comparison is in the private report folder.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
