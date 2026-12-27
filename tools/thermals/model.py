"""Thermal columns and their trigger points from many climbs (P3T-B2).

Each climb gives a leaning centre line. Followed down to the ground it gives the place where the
thermal starts. Climbs that start at the same place describe one source.

Limits: a track shows where pilots flew, so the radius is that of the used core, and the sink ring
is not measured. Pilots record mostly good days and near popular launches.
"""

from __future__ import annotations

import datetime as dt
import math
from collections.abc import Sequence
from dataclasses import dataclass

import numpy as np

from tools.igc.batch import Flight
from tools.thermals.climbs import Climb
from tools.thermals.grid import HeightGrid

SLICE_M = 50.0
GROUP_RADIUS_M = 130.0
# A place is published only with this evidence (P3T plan, privacy).
MIN_FLIGHTS = 5
MIN_PILOTS = 3
MAX_LEAN = 1.2
DEFAULT_RADIUS_M = 75.0  # At about 350 m above the source (estimate, ADR-0017)


@dataclass(frozen=True)
class Column:
    """Centre line of one climb, from its trigger point: x = trigger_x + lean_e * height."""

    climb: Climb
    lean_e: float
    lean_n: float
    trigger_x: float
    trigger_y: float
    ground_m: float
    slices: list[dict[str, float]]

    def centre(self, z: float) -> tuple[float, float]:
        h = z - self.ground_m
        return self.trigger_x + self.lean_e * h, self.trigger_y + self.lean_n * h


def radius_scale(height_m: float) -> float:
    """Widening of a column with height, as in the simulation (ADR-0017)."""
    h = max(0.0, height_m)
    return 0.55 + 1.1 * h / (h + 500.0)


def solar_hour(utc_s: float, lon_deg: float) -> float:
    """Local mean solar time. The equation of time (up to 16 min) is left out."""
    return (utc_s / 3600.0 + lon_deg / 15.0) % 24.0


@dataclass(frozen=True)
class _Line:
    """Straight fit through the slices of one climb."""

    climb: Climb
    slices: list[dict[str, float]]
    z: float  # Altitude of the anchor point, the middle of the climb
    x: float
    y: float
    lean: np.ndarray
    lean_sigma: float
    drive: np.ndarray  # Wind divided by the updraft: what makes a column lean


# A circle centre is known to about this, whatever the receiver (estimate).
_CENTRE_ERROR_M = 25.0
_LEAN_PRIOR_SIGMA = 0.08


def _line(climb: Climb) -> _Line | None:
    slices = []
    first = math.floor(climb.z[0] / SLICE_M) * SLICE_M
    for lo in np.arange(first, climb.z[-1] + SLICE_M, SLICE_M):
        inside = (climb.z >= lo) & (climb.z < lo + SLICE_M)
        if np.count_nonzero(inside) < 8:
            continue
        slices.append(
            {
                "z_m": float(climb.z[inside].mean()),
                "x_m": float(climb.centre_x[inside].mean()),
                "y_m": float(climb.centre_y[inside].mean()),
                "air_climb_ms": float(climb.air_climb_ms[inside].mean()),
                "circle_radius_m": climb.radius_m,
            }
        )
    if len(slices) < 2:
        return None
    # The first slice holds the entry, where the pilot is still searching.
    used = slices[1:] if len(slices) > 3 else slices
    z, x, y = (np.array([s[k] for s in used]) for k in ("z_m", "x_m", "y_m"))
    dz = z - z.mean()
    spread = float(np.dot(dz, dz))
    if spread <= 0.0:
        return None
    lean = np.array([np.dot(dz, x) / spread, np.dot(dz, y) / spread])
    updraft = max(0.8, float(np.mean([s["air_climb_ms"] for s in used])))
    return _Line(
        climb=climb,
        slices=slices,
        z=float(z.mean()),
        x=float(x.mean()),
        y=float(y.mean()),
        lean=lean,
        lean_sigma=_CENTRE_ERROR_M / math.sqrt(spread),
        drive=np.array([climb.wind_e_ms, climb.wind_n_ms]) / updraft,
    )


def rebuild_columns(climbs: Sequence[Climb], heights: HeightGrid) -> list[Column]:
    """Centre line, 50 m slices and trigger point of every climb that allows it.

    A short climb far above the ground says little about its lean, and the error grows on the way
    down. All climbs together tell how much columns lean for their wind and strength. Each line is
    a compromise between that and its own fit, weighted by what the climb really shows.
    """
    lines = [line for line in (_line(c) for c in climbs) if line is not None]
    num = sum(float(np.dot(k.lean, k.drive)) / k.lean_sigma**2 for k in lines)
    den = sum(float(np.dot(k.drive, k.drive)) / k.lean_sigma**2 for k in lines)
    share = min(1.2, max(0.0, num / den)) if den > 0.0 else 0.0
    out = []
    for k in lines:
        own, common = 1.0 / k.lean_sigma**2, 1.0 / _LEAN_PRIOR_SIGMA**2
        if math.hypot(*(k.lean - share * k.drive)) > 4.0 * math.hypot(
            k.lean_sigma, _LEAN_PRIOR_SIGMA
        ):
            continue  # The pilot moved from one thermal to another
        lean = (own * k.lean + common * share * k.drive) / (own + common)
        if math.hypot(*lean) > MAX_LEAN:
            continue
        found = _down_to_ground(k, lean, heights)
        if found is not None:
            out.append(Column(k.climb, float(lean[0]), float(lean[1]), *found, k.slices))
    return out


def _down_to_ground(
    line: _Line, lean: np.ndarray, heights: HeightGrid
) -> tuple[float, float, float] | None:
    for level in np.arange(line.z, float(heights.z.min()) - 1.0, -2.0):
        x = line.x + lean[0] * (level - line.z)
        y = line.y + lean[1] * (level - line.z)
        if not (heights.xs[0] <= x <= heights.xs[-1] and heights.ys[0] <= y <= heights.ys[-1]):
            return None
        ground = float(heights.height(x, y))
        if ground >= level:
            return float(x), float(y), ground
    return None


def _fit_radius(columns: Sequence[Column]) -> tuple[float, bool]:
    """Common Gaussian radius from how the climb falls off sideways, for all climbs of a source."""
    r2, logs, climb_id = [], [], []
    for i, c in enumerate(columns):
        k = c.climb
        h = k.z - c.ground_m
        scale = 0.55 + 1.1 * h / (h + 500.0)
        cx = c.trigger_x + c.lean_e * h
        cy = c.trigger_y + c.lean_n * h
        q = ((k.x - cx) ** 2 + (k.y - cy) ** 2) / scale**2
        ok = (k.air_climb_ms > 0.3) & (h > 120.0) & (q < 120.0**2)
        r2.append(q[ok])
        logs.append(np.log(k.air_climb_ms[ok]))
        climb_id.append(np.full(np.count_nonzero(ok), i))
    a, b, ids = np.concatenate(r2), np.concatenate(logs), np.concatenate(climb_id)
    if a.size < 200:
        return DEFAULT_RADIUS_M, False
    for i in np.unique(ids):
        a[ids == i] -= a[ids == i].mean()
        b[ids == i] -= b[ids == i].mean()
    slope = float(np.dot(a, b) / max(1e-9, np.dot(a, a)))
    if slope >= 0.0:
        return DEFAULT_RADIUS_M, False
    radius = 1.0 / math.sqrt(-slope)
    return (radius, True) if 40.0 <= radius <= 150.0 else (DEFAULT_RADIUS_M, False)


def _core_speed(column: Column, radius_m: float) -> float:
    """Updraft on the axis, from the climb at the circle and the Gaussian profile."""
    k = column.climb
    h = k.z - column.ground_m
    r = radius_m * (0.55 + 1.1 * h / (h + 500.0))
    cx = column.trigger_x + column.lean_e * h
    cy = column.trigger_y + column.lean_n * h
    env = np.exp(-((k.x - cx) ** 2 + (k.y - cy) ** 2) / r**2)
    ok = env > 0.4
    if np.count_nonzero(ok) < 10:
        ok = np.ones_like(env, dtype=bool)
    # Least squares through the origin. The top of the climb, where it dies, weighs little.
    top = np.quantile(k.z, 0.8)
    ok &= k.z <= top
    return float(np.dot(env[ok], k.air_climb_ms[ok]) / np.dot(env[ok], env[ok]))


def group_triggers(columns: Sequence[Column], radius_m: float = GROUP_RADIUS_M) -> list[list[int]]:
    """Mean shift on the trigger points. The result does not depend on the order of the climbs."""
    if not columns:
        return []
    pts = np.array([[c.trigger_x, c.trigger_y] for c in columns])
    modes = pts.copy()
    for _ in range(100):
        d2 = ((modes[:, None, :] - pts[None, :, :]) ** 2).sum(axis=2)
        w = np.exp(-d2 / (0.5 * radius_m) ** 2)
        moved = (w @ pts) / w.sum(axis=1, keepdims=True)
        done = np.abs(moved - modes).max() < 0.01
        modes = moved
        if done:
            break
    order = np.lexsort((modes[:, 1].round(1), modes[:, 0].round(1)))
    groups: list[tuple[np.ndarray, list[int]]] = []
    for i in order:
        for centre, members in groups:
            if np.hypot(*(modes[i] - centre)) < 0.6 * radius_m:
                members.append(int(i))
                break
        else:
            groups.append((modes[i], [int(i)]))
    return [sorted(m) for _, m in groups]


def _sectors(directions: Sequence[float], speeds: Sequence[float]) -> list[list[float]]:
    """Wind directions seen with this source, each widened by 30 degrees and merged."""
    seen = np.zeros(360, dtype=bool)
    for d, s in zip(directions, speeds, strict=True):
        if s < 1.0:
            return []  # Works without wind: no direction to require
        for k in range(-30, 31):
            seen[int(round(d) + k) % 360] = True
    if seen.all():
        return []
    start = int(np.flatnonzero(seen & ~np.roll(seen, 1))[0])
    out = []
    rolled = np.roll(seen, -start)
    edges = np.flatnonzero(np.diff(np.concatenate([[False], rolled, [False]]).astype(int)))
    for a, b in zip(edges[::2], edges[1::2], strict=True):
        out.append([float((start + a) % 360), float((start + b - 1) % 360)])
    return sorted(out)


def _passed(flight: Flight, source: dict, lean: tuple[float, float]) -> bool:
    h = np.clip(flight.z_m - source["ground_m"], 0.0, None)
    d = np.hypot(
        flight.x_m - source["east_m"] - lean[0] * h, flight.y_m - source["north_m"] - lean[1] * h
    )
    return bool(np.any((d < 150.0) & (h > 40.0) & (flight.z_m < source["top_alt_m"])))


def build_sources(
    flights: Sequence[Flight], climbs: Sequence[Climb], heights: HeightGrid, lon_deg: float
) -> list[dict]:
    """Every group of climbs as a thermal source, the best supported first."""
    columns = rebuild_columns(climbs, heights)
    sources = []
    for members in group_triggers(columns):
        group = [columns[i] for i in members]
        radius, measured = _fit_radius(group)
        cores = np.array([_core_speed(c, radius) for c in group])
        flown = {c.climb.flight for c in group}
        pilots = {c.climb.pilot for c in group}
        hours = [solar_hour(c.climb.utc_s, lon_deg) for c in group]
        source = {
            "id": "",
            "east_m": round(float(np.median([c.trigger_x for c in group])), 1),
            "north_m": round(float(np.median([c.trigger_y for c in group])), 1),
            "radius_m": round(radius, 1),
            "radius_measured": measured,
            "strength_p50_ms": round(float(np.quantile(cores, 0.5)), 2),
            "strength_p90_ms": round(float(np.quantile(cores, 0.9)), 2),
            "months": sorted({dt.date.fromisoformat(c.climb.date).month for c in group}),
            "hours": [
                round(max(8.0, float(np.quantile(hours, 0.1)) - 0.5), 1),
                round(min(20.0, float(np.quantile(hours, 0.9)) + 0.5), 1),
            ],
            "wind_sectors_deg": _sectors(
                [c.climb.wind_from_deg for c in group], [c.climb.wind_speed_ms for c in group]
            ),
            "flights": len(flown),
            "pilots": len(pilots),
            "climbs": len(group),
            "days": len({c.climb.date for c in group}),
        }
        source["ground_m"] = round(float(heights.height(source["east_m"], source["north_m"])), 1)
        # Pilots leave before the end, so the usual top is near the highest climbs.
        tops = [float(c.climb.z[-1]) for c in group]
        source["top_alt_m"] = round(
            max(source["ground_m"] + 150.0, float(np.quantile(tops, 0.9))), 0
        )
        lean = (
            float(np.median([c.lean_e for c in group])),
            float(np.median([c.lean_n for c in group])),
        )
        passed = {f.flight for f in flights if _passed(f, source, lean)} | flown
        source["share"] = round(len(flown) / len(passed), 2)
        source["confidence"] = (
            "observed" if len(flown) >= MIN_FLIGHTS and len(pilots) >= MIN_PILOTS else "single"
        )
        sources.append(source)
    sources.sort(key=lambda s: (-s["flights"], s["east_m"], s["north_m"]))
    for i, s in enumerate(sources, start=1):
        s["id"] = f"seen-{i:02d}"
    return sources


def publishable(sources: Sequence[dict]) -> list[dict]:
    """Sources with enough flights and pilots behind them. The rest stays private."""
    return [s for s in sources if s["confidence"] == "observed"]
