"""Where the terrain should release thermals, from sun, slope and ground cover (P3T-B3).

A simple model (estimate): the sun heats each slope, dry and dark ground heats the air more, warm
air creeps up the slope and gathers, and it leaves where the slope ends. It explains places seen in
flights and fills areas nobody flew. It has never been compared with real climbs.
"""

from __future__ import annotations

import math
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from tools.thermals.grid import HeightGrid

# Share of the sun's energy that warms the air, by land cover class (estimates).
CLASS_HEATING = {
    0: 0.55,  # grass and fields
    1: 0.95,  # bare rock
    2: 0.85,  # roads and buildings
    3: 0.75,  # dry scrub
    4: 0.60,  # scattered trees
    5: 0.40,  # forest
    6: 0.95,  # rock outcrop
    7: 0.05,  # lake
}
DEFAULT_HEATING = 0.6
GRID_M = 40.0
FLOW_KEPT = 0.965  # Share of the warm air that reaches the next cell up the slope
EDGE_MARGIN_M = 300.0
SPACING_M = 420.0
KNOWN_VALUE = 0.7  # Least potential of a place that pilots use on most days (estimate)
PLACE_SNAP_M = 350.0  # A known place moves to the best spot of the map this close to it
HOURS = np.arange(9.0, 18.01, 0.5)
MONTH_DAY = {m: 30 * (m - 1) + 15 for m in range(1, 13)}


@dataclass(frozen=True)
class PotentialMap:
    grid: HeightGrid
    potential: np.ndarray  # [0, 1], for the best hour
    peak_hour: np.ndarray  # Solar time at which the warm air gathered here peaks
    aspect_e: np.ndarray  # Mean direction the feeding slopes face
    aspect_n: np.ndarray


def sun_vector(lat_deg: float, day: int, hour: float) -> tuple[float, float, float]:
    """Unit vector towards the sun (east, north, up) in local solar time."""
    decl = math.radians(23.45) * math.sin(2.0 * math.pi * (284 + day) / 365.0)
    lat = math.radians(lat_deg)
    h = math.radians(15.0 * (hour - 12.0))
    return (
        -math.cos(decl) * math.sin(h),
        math.sin(decl) * math.cos(lat) - math.cos(decl) * math.sin(lat) * math.cos(h),
        math.sin(lat) * math.sin(decl) + math.cos(lat) * math.cos(decl) * math.cos(h),
    )


def _blur(a: np.ndarray, times: int) -> np.ndarray:
    for _ in range(times):
        p = np.pad(a, 1, mode="edge")
        a = (
            4 * a
            + 2 * (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:])
            + p[:-2, :-2]
            + p[:-2, 2:]
            + p[2:, :-2]
            + p[2:, 2:]
        ) / 16.0
    return a


def heating_from_landcover(site_dir: Path, grid: HeightGrid) -> np.ndarray:
    """Mean heating factor per cell. Sites without land cover get one value everywhere."""
    path = site_dir / "landcover" / "far_classes.png"
    if not path.exists():
        path = site_dir / "landcover" / "landcover_classes.png"
    if not path.exists():
        return np.full(grid.z.shape, DEFAULT_HEATING)
    import rasterio

    with rasterio.open(path) as src:
        classes = src.read(1)[::-1]  # Row 0 to the south
    lut = np.full(256, DEFAULT_HEATING)
    for k, v in CLASS_HEATING.items():
        lut[k] = v
    factor = lut[classes]
    sums = np.pad(factor.cumsum(0).cumsum(1), ((1, 0), (1, 0)))
    ny, nx = factor.shape
    width = grid.step_m * (grid.z.shape[1] - 1)
    px = nx / width
    cx = (grid.xs - grid.x_min) * px
    cy = (grid.ys - grid.y_min) * (ny / (grid.step_m * (grid.z.shape[0] - 1)))
    half = grid.step_m * px / 2.0
    x0, x1 = (np.clip(np.round(cx + d).astype(int), 0, nx) for d in (-half, half))
    y0, y1 = (np.clip(np.round(cy + d).astype(int), 0, ny) for d in (-half, half))
    total = (
        sums[np.ix_(y1, x1)] - sums[np.ix_(y0, x1)] - sums[np.ix_(y1, x0)] + sums[np.ix_(y0, x0)]
    )
    return total / np.outer(np.maximum(1, y1 - y0), np.maximum(1, x1 - x0))


def _flow_up(z: np.ndarray, sources: np.ndarray) -> np.ndarray:
    """Move warm air from each cell to its higher neighbours, lowest cell first.

    `sources` has one layer per quantity and all layers move together.
    """
    ny, nx = z.shape
    flow = sources.copy()
    steps = [(-1, -1), (-1, 0), (-1, 1), (0, -1), (0, 1), (1, -1), (1, 0), (1, 1)]
    dist = [math.sqrt(2.0) if a and b else 1.0 for a, b in steps]
    for flat in np.argsort(z, axis=None, kind="stable"):
        iy, ix = divmod(int(flat), nx)
        here = z[iy, ix]
        rises = []
        for (dy, dx), d in zip(steps, dist, strict=True):
            y, x = iy + dy, ix + dx
            if 0 <= y < ny and 0 <= x < nx and z[y, x] > here:
                rises.append((y, x, ((z[y, x] - here) / d) ** 1.5))
        total = sum(r[2] for r in rises)
        for y, x, w in rises:
            flow[:, y, x] += FLOW_KEPT * w / total * flow[:, iy, ix]
    return flow


def potential_map(
    heights: HeightGrid, heating: np.ndarray, lat_deg: float, month: int = 6
) -> PotentialMap:
    """Thermal potential for a clear day in the given month."""
    z = _blur(heights.z, 2)
    gy, gx = np.gradient(z, heights.step_m)
    norm = np.sqrt(gx * gx + gy * gy + 1.0)
    layers = []
    for hour in HOURS:
        e, n, u = sun_vector(lat_deg, MONTH_DAY[month], float(hour))
        facing = np.clip((-gx * e - gy * n + u) / norm, 0.0, None) if u > 0.05 else 0.0 * z
        layers.append(facing * heating)
    heat = np.array(layers)
    # The ground gives back its heat over the next hour or so.
    for k in range(1, heat.shape[0]):
        heat[k] = 0.5 * heat[k] + 0.5 * heat[k - 1]
    slope = np.hypot(gx, gy)
    total = heat.sum(axis=0)
    safe = np.maximum(slope, 1e-6)
    feeding = np.stack([-gx / safe * total * np.minimum(1, slope / 0.05), -gy / safe * total])
    flow = _flow_up(z, np.concatenate([heat, feeding]))
    gathered = flow[: heat.shape[0]]

    # Warm air lets go where the ground stops rising: spurs, crests and the top edge of slopes.
    broad = _blur(z, 40)
    edge = np.clip((z - broad) / 25.0, -0.6, 1.5)
    bend = -(
        np.gradient(np.gradient(z, axis=0), axis=0) + np.gradient(np.gradient(z, axis=1), axis=1)
    )
    release = np.clip(1.0 + 0.5 * edge + 0.25 * np.clip(bend / 2.0, -1.0, 2.0), 0.15, None)
    score = np.log1p(gathered.max(axis=0)) * release
    score = _blur(score, 1)
    lo, hi = np.quantile(score, 0.05), float(score.max())
    top = gathered.argmax(axis=0)
    e, n = flow[-2], flow[-1]
    size = np.maximum(1e-9, np.hypot(e, n))
    return PotentialMap(
        heights, np.clip((score - lo) / (hi - lo), 0.0, 1.0), HOURS[top], e / size, n / size
    )


def _source(
    pot: PotentialMap, name: str, iy: int, ix: int, top_m: float | None, least: float = 0.0
) -> dict:
    """Source at one cell of the map. `top_m` is the usual ceiling of the region."""
    grid = pot.grid
    value = max(least, float(pot.potential[iy, ix]))
    x, y = float(grid.xs[ix]), float(grid.ys[iy])
    ground = float(grid.height(x, y))
    aspect = math.degrees(math.atan2(pot.aspect_e[iy, ix], pot.aspect_n[iy, ix])) % 360.0
    # The air is most unstable about an hour and a half after the slope is warmest.
    peak = float(pot.peak_hour[iy, ix]) + 1.5
    # Core speed, not the climb of the pilot: a wing in a turn climbs about half of it.
    p50 = 2.2 + 1.8 * value
    top = ground + 900.0 + 250.0 * value
    if top_m is not None:
        top = min(max(top, top_m), ground + 1900.0)
    return {
        "id": name,
        "main": False,
        "east_m": round(x, 1),
        "north_m": round(y, 1),
        "ground_m": round(ground, 1),
        "radius_m": round(65.0 + 20.0 * value, 1),
        "strength_p50_ms": round(p50, 2),
        "strength_p90_ms": round(1.4 * p50, 2),
        "top_alt_m": round(top, 0),
        "share": round(0.3 + 0.5 * value, 2),
        "months": [3, 4, 5, 6, 7, 8, 9, 10],
        "hours": [round(max(10.0, peak - 2.5), 1), round(min(19.0, peak + 3.0), 1)],
        # Wind that blows up the feeding slopes helps, wind over the back tears it off.
        "wind_sectors_deg": [
            [round((aspect - 80.0) % 360.0, 0), round((aspect + 80.0) % 360.0, 0)]
        ],
        "confidence": "terrain",
        "flights": 0,
        "pilots": 0,
        "potential": round(value, 2),
    }


def known_sources(
    pot: PotentialMap, places: Sequence[dict], top_m: float | None = None
) -> list[dict]:
    """Main sources at places that pilots describe, each on the best spot of the map near it."""
    xx, yy = np.meshgrid(pot.grid.xs, pot.grid.ys)
    out = []
    for p in places:
        near = np.hypot(xx - p["east_m"], yy - p["north_m"]) <= p.get("snap_m", PLACE_SNAP_M)
        iy, ix = np.unravel_index(int(np.argmax(np.where(near, pot.potential, -1.0))), xx.shape)
        source = _source(pot, p["id"], int(iy), int(ix), top_m, KNOWN_VALUE)
        # Pilots climb there on westerly breeze days, whatever the map says of its slopes.
        out.append(source | {"main": True, "wind_sectors_deg": [], "share": 0.8})
    return out


def terrain_sources(
    pot: PotentialMap,
    taken: list[dict],
    count: int = 14,
    spacing_m: float = SPACING_M,
    top_m: float | None = None,
) -> list[dict]:
    """The best places of the map as sources, away from each other and from `taken`."""
    grid = pot.grid
    xx, yy = np.meshgrid(grid.xs, grid.ys)
    free = (
        (xx > grid.xs[0] + EDGE_MARGIN_M)
        & (xx < grid.xs[-1] - EDGE_MARGIN_M)
        & (yy > grid.ys[0] + EDGE_MARGIN_M)
        & (yy < grid.ys[-1] - EDGE_MARGIN_M)
    )
    for s in taken:
        free &= np.hypot(xx - s["east_m"], yy - s["north_m"]) > spacing_m
    score = np.where(free, pot.potential, -1.0)
    out: list[dict] = []
    while len(out) < count:
        k = int(np.argmax(score))
        iy, ix = divmod(k, score.shape[1])
        value = float(score[iy, ix])
        if value < 0.35:
            break
        x, y = float(grid.xs[ix]), float(grid.ys[iy])
        score[np.hypot(xx - x, yy - y) < spacing_m] = -1.0
        out.append(_source(pot, f"terrain-{len(out) + 1:02d}", iy, ix, top_m))
    return out
