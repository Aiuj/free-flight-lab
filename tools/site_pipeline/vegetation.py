"""Aerial-imagery landcover classification and deterministic vegetation placement (P1).

Classifies Provence / La Romaniere land cover directly from approved IGN BD ORTHO RGB
imagery + IGN RGE ALTI 1 m terrain (elevation & slope) using only approved packages
(numpy, pillow, matplotlib).

Outputs under `<site_dir>/landcover/` (git-ignored, locally regenerated):
- `landcover_classes.png`: 8-bit single-channel PNG covering site bounds north-to-south:
    0 = open_grass_meadow
    1 = bare_rock_cliff
    2 = road_built_up
    3 = garrigue_scrub
    4 = scattered_trees
    5 = dense_forest
    6 = rock_outcrop
- `vegetation_instances.csv`: UTF-8, LF, invariant '.' decimals:
    east_m,north_m,up_m,class_id,height_m,crown_radius_m,yaw_deg
- `landcover_meta.json`: provenance, class table, clear zones, RNG seed, counts, SHA-256.

Optional visual verification plot (e.g. `build/demo/romaniere_ortho_vegetation.png`).
"""

from __future__ import annotations

import argparse
import json
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import matplotlib

matplotlib.use("Agg")
import matplotlib.patches as mpatches
import matplotlib.pyplot as plt
import numpy as np
import rasterio
from PIL import Image

from tools.site_pipeline.acquire_ortho import IGN_ORTHO_ATTRIBUTION, IGN_ORTHO_LICENCE
from tools.site_pipeline.resample_site import DEFAULT_REAL_SITE_DIR, canopy_height_path
from tools.site_pipeline.terrain import TerrainProvider, sha256_file
from tools.site_pipeline.ue_terrain import sample_terrain_grid_vectorized

CLASS_OPEN_GRASS = 0
CLASS_BARE_ROCK_CLIFF = 1
CLASS_ROAD_BUILT_UP = 2
CLASS_GARRIGUE_SCRUB = 3
CLASS_SCATTERED_TREES = 4
CLASS_DENSE_FOREST = 5
CLASS_ROCK_OUTCROP = 6
CLASS_WATER = 7  # Only sites with a mapped lake

CLASS_NAMES: dict[int, str] = {
    CLASS_OPEN_GRASS: "open_grass_meadow",
    CLASS_BARE_ROCK_CLIFF: "bare_rock_cliff",
    CLASS_ROAD_BUILT_UP: "road_built_up",
    CLASS_GARRIGUE_SCRUB: "garrigue_scrub",
    CLASS_SCATTERED_TREES: "scattered_trees",
    CLASS_DENSE_FOREST: "dense_forest",
    CLASS_ROCK_OUTCROP: "rock_outcrop",
    CLASS_WATER: "water",
}

# Distinct visualization palette (RGB 0..255) for diagnostic plot
CLASS_PALETTE_RGB: dict[int, tuple[int, int, int]] = {
    CLASS_OPEN_GRASS: (195, 212, 132),
    CLASS_BARE_ROCK_CLIFF: (178, 166, 152),
    CLASS_ROAD_BUILT_UP: (132, 132, 140),
    CLASS_GARRIGUE_SCRUB: (146, 156, 86),
    CLASS_SCATTERED_TREES: (78, 128, 62),
    CLASS_DENSE_FOREST: (34, 82, 38),
    CLASS_ROCK_OUTCROP: (212, 184, 148),
    CLASS_WATER: (60, 110, 170),
}

DEFAULT_LAUNCH_CLEAR_RADIUS_M = 30.0
DEFAULT_LANDING_CLEAR_RADIUS_M = 60.0
DEFAULT_VEG_RNG_SEED = 20261220


@dataclass(frozen=True)
class ClearZone:
    """Circular exclusion zone where vegetation/rock instances (classes 3..6) are forbidden."""

    name: str
    east_m: float
    north_m: float
    radius_m: float


@dataclass(frozen=True)
class VegetationReport:
    """Summary of aerial-imagery landcover classification and instance generation."""

    site_dir: Path
    landcover_png_path: Path
    instances_csv_path: Path
    meta_json_path: Path
    plot_png_path: Path | None
    grid_size_px: int
    total_instances: int
    counts_by_class: dict[int, int]
    pixel_fractions_by_class: dict[int, float]


def _box_mean(arr: np.ndarray, radius: int) -> np.ndarray:
    """Fast O(N) 2D box filter mean using integral images (zero scipy dependency)."""
    if radius <= 0:
        return arr.astype(np.float32, copy=True)
    padded = np.pad(arr.astype(np.float64), radius, mode="edge")
    # Prepend zero row & column for clean integral-image indexing
    h, w = padded.shape
    cs = np.zeros((h + 1, w + 1), dtype=np.float64)
    cs[1:, 1:] = np.cumsum(np.cumsum(padded, axis=0), axis=1)
    k = 2 * radius + 1
    out_h, out_w = arr.shape
    total = (
        cs[k : k + out_h, k : k + out_w]
        - cs[0:out_h, k : k + out_w]
        - cs[k : k + out_h, 0:out_w]
        + cs[0:out_h, 0:out_w]
    )
    return (total / float(k * k)).astype(np.float32)


def _box_std(arr: np.ndarray, radius: int) -> np.ndarray:
    """Fast O(N) local standard deviation via box filter."""
    mean = _box_mean(arr, radius)
    mean_sq = _box_mean(arr * arr, radius)
    var = np.maximum(mean_sq - mean * mean, 0.0)
    return np.sqrt(var).astype(np.float32)


def compute_slope_deg(elevation_m: np.ndarray, cell_size_m: float) -> np.ndarray:
    """Compute terrain slope angle in degrees from a north-to-south elevation grid."""
    dz_dy, dz_dx = np.gradient(elevation_m.astype(np.float64), cell_size_m)
    grad_mag = np.hypot(dz_dx, dz_dy)
    return np.degrees(np.arctan(grad_mag)).astype(np.float32)


def classify_landcover_from_ortho_and_dem(
    ortho_rgb_u8: np.ndarray,
    elevation_m: np.ndarray,
    cell_size_m: float,
    *,
    x_min: float,
    x_max: float,
    y_min: float,
    y_max: float,
    clear_zones: list[ClearZone] | None = None,
    vegetation: str = "provence",
) -> np.ndarray:
    """Classify Provence land cover from aligned north-to-south RGB ortho and DEM arrays.

    Args:
        ortho_rgb_u8: (H, W, 3) uint8 RGB image (row 0 = north y_max, col 0 = west x_min).
        elevation_m: (H, W) float elevation array in metres aligned with ortho_rgb_u8.
        cell_size_m: pixel spacing in metres.
        x_min, x_max, y_min, y_max: site ENU bounds in metres.
        clear_zones: list of ClearZone where classes 3..6 are forced to open grass (0).

    Returns:
        (H, W) uint8 class ID map with values in 0..6.
    """
    if ortho_rgb_u8.ndim != 3 or ortho_rgb_u8.shape[2] != 3:
        raise ValueError(f"Expected (H, W, 3) RGB array, got {ortho_rgb_u8.shape}")
    if elevation_m.shape != ortho_rgb_u8.shape[:2]:
        raise ValueError(f"DEM shape {elevation_m.shape} != ortho shape {ortho_rgb_u8.shape[:2]}")

    rgb = ortho_rgb_u8.astype(np.float32) / 255.0
    r = rgb[:, :, 0]
    g = rgb[:, :, 1]
    b = rgb[:, :, 2]

    # Spectral vegetation & reflectance indices
    lum = 0.299 * r + 0.587 * g + 0.114 * b
    max_c = np.maximum(np.maximum(r, g), b)
    min_c = np.minimum(np.minimum(r, g), b)
    sat = (max_c - min_c) / (max_c + 1e-5)

    exg = 2.0 * g - r - b
    gli = (2.0 * g - r - b) / (2.0 * g + r + b + 1e-5)
    vari = (g - r) / (g + r - b + 1e-5)

    # Local canopy texture (shadow/crown roughness) over ~6-10 m window
    tex_radius = max(1, int(round(4.0 / max(cell_size_m, 0.5))))
    lum_std = _box_std(lum, tex_radius)
    lum_smooth = _box_mean(lum, tex_radius)
    gli_smooth = _box_mean(gli, max(1, tex_radius // 2))

    slope_deg = compute_slope_deg(elevation_m, cell_size_m)

    # Start with open grass / meadow (0)
    classes = np.full(elevation_m.shape, CLASS_OPEN_GRASS, dtype=np.uint8)

    # 1. Steep cliffs (Barres Rouges limestone escarpments): slope >= 32 deg -> bare rock cliff
    if vegetation != "provence":
        # Mountain pastures and woods stay green on slopes where Provence shows bare rock.
        green = (gli_smooth > 0.02) | (lum_smooth < 0.25)
        cliff_mask = (slope_deg >= 50.0) | ((slope_deg >= 32.0) & ~green)
    else:
        cliff_mask = slope_deg >= 32.0
    classes[cliff_mask] = CLASS_BARE_ROCK_CLIFF

    # 2. Roads / built-up / roofs on gentle terrain (slope < 18 deg):
    #    - pale low-saturation asphalt/concrete/gravel OR terracotta roofs
    pale_urban = (sat < 0.14) & (lum > 0.44) & (gli < 0.01) & (slope_deg < 18.0)
    terracotta_roof = (
        (r > g + 0.07) & (r > b + 0.11) & (lum > 0.34) & (vari < -0.08) & (slope_deg < 18.0)
    )
    road_built_mask = (~cliff_mask) & (pale_urban | terracotta_roof)
    classes[road_built_mask] = CLASS_ROAD_BUILT_UP

    # 3. Rocky outcrops on moderate-to-steep slopes (18..32 deg) with bright bare limestone
    rock_outcrop_mask = (
        (~cliff_mask)
        & (~road_built_mask)
        & (slope_deg >= 18.0)
        & (lum > 0.42)
        & (sat < 0.22)
        & (gli < 0.015)
    )
    classes[rock_outcrop_mask] = CLASS_ROCK_OUTCROP

    # 4. Vegetation classes (strictly excluded from cliffs, roads/built-up, and bright outcrops)
    veg_eligible = (~cliff_mask) & (~road_built_mask) & (~rock_outcrop_mask) & (slope_deg < 32.0)

    # Mediterranean Aleppo pine / Holm oak dense forest:
    # Dark canopy (low luminance), green/olive spectral signature, and real crown/shadow texture
    # (excludes smooth flat agricultural fields with low local texture variance)
    dense_forest_mask = (
        veg_eligible
        & (lum_smooth < 0.30)
        & (lum < 0.34)
        & ((gli_smooth > 0.008) | (exg > 0.004) | (vari > -0.04))
        & ((lum_std > 0.055) | (lum_smooth < 0.22))
    )
    classes[dense_forest_mask] = CLASS_DENSE_FOREST

    # Scattered trees / olive groves / hedgerows / pine-oak woodland edges:
    # Textured tree crowns (must show crown/shadow contrast so smooth crops stay open_grass)
    scattered_mask = (
        veg_eligible
        & (~dense_forest_mask)
        & (
            ((lum < 0.33) & (lum_std > 0.048) & ((gli > 0.008) | (exg > 0.005)))
            | ((lum_smooth < 0.38) & (lum_std > 0.072) & (gli_smooth > 0.004))
        )
    )
    classes[scattered_mask] = CLASS_SCATTERED_TREES

    # Garrigue / maquis scrub:
    # Characteristic Provence hillside scrub on slopes (>= 6 deg) or rough dry scrubland
    garrigue_mask = (
        veg_eligible
        & (~dense_forest_mask)
        & (~scattered_mask)
        & (
            ((slope_deg >= 6.0) & (lum < 0.48) & ((gli > -0.01) | (vari > -0.07)))
            | ((lum < 0.36) & (lum_std > 0.036) & (sat > 0.10) & (gli > 0.0))
        )
    )
    classes[garrigue_mask] = CLASS_GARRIGUE_SCRUB

    # Enforce clear zones around Launch 1875 and Landing 1876
    if clear_zones:
        h, w = classes.shape
        xs = np.linspace(x_min, x_max, w, dtype=np.float64)
        ys = np.linspace(y_max, y_min, h, dtype=np.float64)
        xx, yy = np.meshgrid(xs, ys)
        for cz in clear_zones:
            dist_sq = (xx - cz.east_m) ** 2 + (yy - cz.north_m) ** 2
            in_cz = dist_sq <= (cz.radius_m * cz.radius_m)
            # Force vegetation/rock classes inside clear zones to open grass
            classes[in_cz & (classes >= CLASS_GARRIGUE_SCRUB)] = CLASS_OPEN_GRASS

    return classes


def extract_clear_zones(terrain: TerrainProvider) -> list[ClearZone]:
    """Build Launch 1875 (30 m) and Landing 1876 (60 m) clear zones from site overlay.json."""
    sports = terrain.manifest.get("sports", {})
    overlay_rel = sports.get("paragliding")
    if not overlay_rel:
        return []
    overlay_path = terrain.site_dir / overlay_rel
    if not overlay_path.exists():
        return []

    overlay = json.loads(overlay_path.read_text(encoding="utf-8"))
    zones: list[ClearZone] = []
    if "launch" in overlay:
        lx, ly, _ = terrain.frame.wgs84_to_local(
            float(overlay["launch"]["lat_deg"]),
            float(overlay["launch"]["lon_deg"]),
            0.0,
        )
        zones.append(
            ClearZone(
                name=str(overlay["launch"].get("name", "Launch 1875")),
                east_m=lx,
                north_m=ly,
                radius_m=DEFAULT_LAUNCH_CLEAR_RADIUS_M,
            )
        )
    if "landing" in overlay:
        ax, ay, _ = terrain.frame.wgs84_to_local(
            float(overlay["landing"]["lat_deg"]),
            float(overlay["landing"]["lon_deg"]),
            0.0,
        )
        zones.append(
            ClearZone(
                name=str(overlay["landing"].get("name", "Landing 1876")),
                east_m=ax,
                north_m=ay,
                radius_m=DEFAULT_LANDING_CLEAR_RADIUS_M,
            )
        )
    for key, radius in (
        ("launches", DEFAULT_LAUNCH_CLEAR_RADIUS_M),
        ("landings", DEFAULT_LANDING_CLEAR_RADIUS_M),
    ):
        for place in overlay.get(key, []):
            east, north, _ = terrain.frame.wgs84_to_local(
                float(place["lat_deg"]), float(place["lon_deg"])
            )
            zones.append(ClearZone(str(place["name"]), east, north, radius))
    return zones


CROWN_SEARCH_RADIUS_M = 3.8


def snap_to_photo_crowns(
    px: np.ndarray,
    py: np.ndarray,
    luminance: np.ndarray,
    *,
    x_min: float,
    x_max: float,
    y_min: float,
    y_max: float,
    search_radius_m: float = CROWN_SEARCH_RADIUS_M,
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Move plant positions to the darkest photo spot nearby, which is usually a crown.

    Args:
        luminance: north-to-south pixel grid whose outer edges lie on the site bounds.

    Returns:
        (east_m, north_m, first_at_spot). `first_at_spot` is False for a plant that ends on a
        spot already taken, so one photographed crown never carries two plants.
    """
    h, w = luminance.shape
    dx = (x_max - x_min) / w
    dy = (y_max - y_min) / h
    smooth = _box_mean(luminance, 1)
    col0 = np.clip(((px - x_min) / dx).astype(np.int64), 0, w - 1)
    row0 = np.clip(((y_max - py) / dy).astype(np.int64), 0, h - 1)
    best_col, best_row = col0.copy(), row0.copy()
    best = smooth[row0, col0].copy()
    reach_c, reach_r = int(search_radius_m / dx), int(search_radius_m / dy)
    for dr in range(-reach_r, reach_r + 1):
        for dc in range(-reach_c, reach_c + 1):
            if (dr * dy) ** 2 + (dc * dx) ** 2 > search_radius_m**2:
                continue
            row = np.clip(row0 + dr, 0, h - 1)
            col = np.clip(col0 + dc, 0, w - 1)
            value = smooth[row, col]
            better = value < best
            best = np.where(better, value, best)
            best_row = np.where(better, row, best_row)
            best_col = np.where(better, col, best_col)
    first = np.zeros(px.shape, dtype=bool)
    first[np.unique(best_row * w + best_col, return_index=True)[1]] = True
    return x_min + (best_col + 0.5) * dx, y_max - (best_row + 0.5) * dy, first


MIN_SHRUB_HEIGHT_M = 0.6
MIN_TREE_HEIGHT_M = 3.0
FOREST_COVER_FRACTION = 0.55
MAX_PLANT_HEIGHT_M = 30.0  # taller returns here are pylons and masts


def _shifted_max(arr: np.ndarray, radius: int) -> np.ndarray:
    """Maximum over a square window of 2*radius+1 cells."""
    out = arr
    for axis in (0, 1):
        src = np.pad(out, [(radius, radius) if a == axis else (0, 0) for a in (0, 1)])
        n = arr.shape[axis]
        out = np.take(src, range(0, n), axis=axis)
        for k in range(1, 2 * radius + 1):
            np.maximum(out, src[k : k + n] if axis == 0 else src[:, k : k + n], out=out)
    return out


def building_mask(canopy_m: np.ndarray, class_map: np.ndarray) -> np.ndarray:
    """Cells of tall objects that are buildings: smooth on top, or roof-coloured in the photo.

    `canopy_m` and `class_map` cover the same bounds; `class_map` is sampled at the cell centres.
    """
    h, w = canopy_m.shape
    rows = np.minimum((np.arange(h) + 0.5) * class_map.shape[0] / h, class_map.shape[0] - 1)
    cols = np.minimum((np.arange(w) + 0.5) * class_map.shape[1] / w, class_map.shape[1] - 1)
    built_colour = class_map[rows.astype(np.int64)][:, cols.astype(np.int64)] == CLASS_ROAD_BUILT_UP
    # A pitched roof is a plane, so its second difference is near zero. A crown's is not.
    bend = np.zeros_like(canopy_m)
    bend[1:-1] += np.abs(canopy_m[2:] - 2 * canopy_m[1:-1] + canopy_m[:-2])
    bend[:, 1:-1] += np.abs(canopy_m[:, 2:] - 2 * canopy_m[:, 1:-1] + canopy_m[:, :-2])
    tall = canopy_m > 2.0
    smooth = _box_mean(((bend < 0.35) & tall).astype(np.float32), 2) > 0.6
    coloured = _box_mean(built_colour.astype(np.float32), 2) > 0.5
    core = (smooth | coloured) & tall
    return (_shifted_max(core.astype(np.float32), 2) > 0) & (canopy_m > MIN_SHRUB_HEIGHT_M)


def refine_classes_with_canopy(
    class_map: np.ndarray,
    canopy_m: np.ndarray,
    buildings: np.ndarray,
    clear_zones: list[ClearZone],
    bounds: tuple[float, float, float, float],
) -> np.ndarray:
    """Replace the plant classes guessed from colour by the ones measured from canopy height."""
    x_min, x_max, y_min, y_max = bounds
    h, w = class_map.shape
    xs = np.linspace(x_min, x_max, w)
    ys = np.linspace(y_max, y_min, h)
    ch, cw = canopy_m.shape
    ci = np.clip(((xs - x_min) / (x_max - x_min) * cw).astype(np.int64), 0, cw - 1)
    ri = np.clip(((y_max - ys) / (y_max - y_min) * ch).astype(np.int64), 0, ch - 1)
    plants = np.where(buildings, 0.0, canopy_m)
    cover = _box_mean((plants > MIN_TREE_HEIGHT_M).astype(np.float32), 8)[ri][:, ci]
    height = plants[ri][:, ci]
    out = class_map.copy()
    guessed = np.isin(out, (CLASS_GARRIGUE_SCRUB, CLASS_SCATTERED_TREES, CLASS_DENSE_FOREST))
    out[guessed] = CLASS_OPEN_GRASS
    out[(height > MIN_SHRUB_HEIGHT_M) & (out != CLASS_ROAD_BUILT_UP)] = CLASS_GARRIGUE_SCRUB
    tree = height > MIN_TREE_HEIGHT_M
    out[tree] = CLASS_SCATTERED_TREES
    out[tree & (cover > FOREST_COVER_FRACTION)] = CLASS_DENSE_FOREST
    out[buildings[ri][:, ci]] = CLASS_ROAD_BUILT_UP
    xx, yy = np.meshgrid(xs, ys)
    for cz in clear_zones:
        inside = (xx - cz.east_m) ** 2 + (yy - cz.north_m) ** 2 <= cz.radius_m**2
        out[inside & (out >= CLASS_GARRIGUE_SCRUB)] = CLASS_OPEN_GRASS
    return out


def _measured_crown_radius(
    plants: np.ndarray, rows: np.ndarray, cols: np.ndarray, typical_m: np.ndarray, cell_m: float
) -> np.ndarray:
    """Radius of the disc with the same area as the crown around each top.

    The crown is the nearby canopy above half the top's height. In a closed canopy neighbours merge,
    so the result stays within a factor of the radius typical for the height.
    """
    reach = 6
    h, w = plants.shape
    half = 0.5 * plants[rows, cols]
    area = np.zeros(rows.shape, dtype=np.float64)
    for dr in range(-reach, reach + 1):
        for dc in range(-reach, reach + 1):
            near = (dr * dr + dc * dc) * cell_m**2 <= (1.8 * typical_m) ** 2
            r, c = rows + dr, cols + dc
            inside = near & (r >= 0) & (r < h) & (c >= 0) & (c < w)
            area += inside & (plants[np.clip(r, 0, h - 1), np.clip(c, 0, w - 1)] >= half)
    return np.clip(np.sqrt(area * cell_m**2 / np.pi), 0.7 * typical_m, 1.7 * typical_m)


def plants_from_canopy(
    canopy_m: np.ndarray,
    buildings: np.ndarray,
    *,
    bounds: tuple[float, float, float, float],
    clear_zones: list[ClearZone],
    rng_seed: int,
    max_plants: int,
    max_height_m: float = MAX_PLANT_HEIGHT_M,
    min_height_m: float = MIN_SHRUB_HEIGHT_M,
) -> list[tuple[float, float, int, float, float, float]]:
    """One plant per crown top measured by the LiDAR, with its real position and height.

    A cell is a crown top when nothing is higher within a radius that grows with its height.
    Beyond the cap, the plants that matter least go first: low ones far from launch and landing.
    Returns (east_m, north_m, class_id, height_m, crown_radius_m, yaw_deg).
    """
    x_min, x_max, y_min, y_max = bounds
    h, w = canopy_m.shape
    dx, dy = (x_max - x_min) / w, (y_max - y_min) / h
    rng = np.random.default_rng(rng_seed)
    plants = np.where(buildings | (canopy_m > max_height_m), 0.0, canopy_m)
    cover = _box_mean((plants > MIN_TREE_HEIGHT_M).astype(np.float32), 8)
    # Break ties between equal neighbours, always the same way for a given seed.
    ranked = plants + rng.uniform(0.0, 0.01, size=plants.shape).astype(np.float32)
    top = np.zeros(plants.shape, dtype=bool)
    bands = ((MIN_SHRUB_HEIGHT_M, 1), (MIN_TREE_HEIGHT_M, 2), (8.0, 3), (14.0, 4), (np.inf, 0))
    for (lo, radius), (hi, _) in zip(bands[:-1], bands[1:], strict=True):
        in_band = (plants >= lo) & (plants < hi)
        top |= in_band & (ranked >= _shifted_max(ranked, radius))

    top &= plants >= min_height_m

    rows, cols = np.nonzero(top)
    height = plants[rows, cols]
    east = x_min + (cols + 0.5) * dx
    north = y_max - (rows + 0.5) * dy
    keep = np.ones(east.shape, dtype=bool)
    nearest = np.full(east.shape, np.inf)
    for cz in clear_zones:
        d = np.hypot(east - cz.east_m, north - cz.north_m)
        keep &= d > cz.radius_m
        nearest = np.minimum(nearest, d)
    if not clear_zones:
        nearest[:] = 0.0
    # Apparent size from the flying area, so distant scrub is dropped before nearby scrub.
    importance = np.where(keep, height / (300.0 + nearest), -1.0)
    chosen = np.argsort(-importance, kind="stable")[: min(max_plants, int(keep.sum()))]
    chosen.sort()

    z = height[chosen].astype(np.float64)
    shrub = z < MIN_TREE_HEIGHT_M
    forest = ~shrub & (cover[rows[chosen], cols[chosen]] > FOREST_COVER_FRACTION)
    class_ids = np.where(
        shrub, CLASS_GARRIGUE_SCRUB, np.where(forest, CLASS_DENSE_FOREST, CLASS_SCATTERED_TREES)
    )
    typical = np.where(shrub, 0.55 + 0.45 * z, np.where(forest, 0.9 + 0.23 * z, 0.8 + 0.32 * z))
    radius = _measured_crown_radius(plants, rows[chosen], cols[chosen], typical, dx)
    yaw = rng.uniform(0.0, 360.0, size=chosen.size)
    return [
        (float(east[i]), float(north[i]), int(c), float(zz), float(r), float(a))
        for i, c, zz, r, a in zip(chosen, class_ids, z, radius, yaw, strict=True)
    ]


def sample_vegetation_instances(
    class_map: np.ndarray,
    terrain: TerrainProvider,
    *,
    clear_zones: list[ClearZone] | None = None,
    rng_seed: int = DEFAULT_VEG_RNG_SEED,
    max_instances: int = 100000,
    photo_luminance: np.ndarray | None = None,
    measured_plants: list[tuple[float, float, int, float, float, float]] | None = None,
) -> list[tuple[float, float, float, int, float, float, float]]:
    """Deterministically sample HISM-ready vegetation & rock instances from the class map.

    Returns list of tuples:
        (east_m, north_m, up_m, class_id, height_m, crown_radius_m, yaw_deg)

    With `photo_luminance`, plants (not rocks) stand on the crowns visible in the aerial photo.
    With `measured_plants` (from the LiDAR canopy), only the rocks are sampled.
    """
    rng = np.random.default_rng(rng_seed)
    h, w = class_map.shape
    x_min, x_max = terrain.x_min, terrain.x_max
    y_min, y_max = terrain.y_min, terrain.y_max
    dx = (x_max - x_min) / max(w - 1, 1)
    dy = (y_max - y_min) / max(h - 1, 1)

    # Per-class stratified jittered-grid spacing & Provence morphology parameters:
    # (class_id, grid_spacing_m, jitter_m, height_min_m, height_max_m, radius_min_m, radius_max_m)
    class_specs = [
        (CLASS_DENSE_FOREST, 10.0, 4.0, 8.0, 17.5, 3.0, 6.2),
        (CLASS_SCATTERED_TREES, 15.0, 6.0, 5.0, 12.5, 2.2, 4.8),
        (CLASS_GARRIGUE_SCRUB, 9.0, 3.8, 0.9, 2.8, 1.2, 2.4),
        (CLASS_ROCK_OUTCROP, 36.0, 13.0, 1.0, 4.2, 1.2, 3.8),
    ]

    candidates: list[tuple[float, float, int, float, float, float]] = []
    if measured_plants is not None:
        candidates = list(measured_plants)
        class_specs = class_specs[-1:]
    margin = 5.0

    for class_id, spacing, jitter, h_lo, h_hi, r_lo, r_hi in class_specs:
        gx = np.arange(x_min + margin, x_max - margin, spacing, dtype=np.float64)
        gy = np.arange(y_min + margin, y_max - margin, spacing, dtype=np.float64)
        xx, yy = np.meshgrid(gx, gy)
        px = xx.ravel() + rng.uniform(-jitter, jitter, size=xx.size)
        py = yy.ravel() + rng.uniform(-jitter, jitter, size=yy.size)

        px = np.clip(px, x_min + 1.0, x_max - 1.0)
        py = np.clip(py, y_min + 1.0, y_max - 1.0)
        first_at_spot = np.ones(px.shape, dtype=bool)
        if photo_luminance is not None and class_id != CLASS_ROCK_OUTCROP:
            px, py, first_at_spot = snap_to_photo_crowns(
                px, py, photo_luminance, x_min=x_min, x_max=x_max, y_min=y_min, y_max=y_max
            )

        cols = np.clip(np.rint((px - x_min) / dx).astype(np.int64), 0, w - 1)
        rows = np.clip(np.rint((y_max - py) / dy).astype(np.int64), 0, h - 1)
        matches = (class_map[rows, cols] == class_id) & first_at_spot

        if clear_zones and np.any(matches):
            for cz in clear_zones:
                dist_sq = (px - cz.east_m) ** 2 + (py - cz.north_m) ** 2
                matches &= dist_sq > (cz.radius_m * cz.radius_m)

        idx = np.flatnonzero(matches)
        if idx.size == 0:
            continue

        heights = rng.uniform(h_lo, h_hi, size=idx.size)
        radii = rng.uniform(r_lo, r_hi, size=idx.size)
        yaws = rng.uniform(0.0, 360.0, size=idx.size)

        for i, k in enumerate(idx):
            candidates.append(
                (
                    float(px[k]),
                    float(py[k]),
                    int(class_id),
                    float(heights[i]),
                    float(radii[i]),
                    float(yaws[i]),
                )
            )

    # Deterministic VR budget cap if needed
    if max_instances > 0 and len(candidates) > max_instances:
        keep_idx = np.sort(rng.choice(len(candidates), size=max_instances, replace=False))
        candidates = [candidates[int(i)] for i in keep_idx]

    # Sample exact terrain elevation from TerrainProvider (matches libwindsim::HeightmapTerrain)
    instances: list[tuple[float, float, float, int, float, float, float]] = []
    for east_m, north_m, class_id, height_m, radius_m, yaw_deg in candidates:
        s = terrain.sample(east_m, north_m)
        if not s.in_bounds:
            continue
        instances.append((east_m, north_m, s.height_m, class_id, height_m, radius_m, yaw_deg))

    return instances


def _render_verification_plot(
    ortho_rgb_u8: np.ndarray,
    class_map: np.ndarray,
    instances: list[tuple[float, float, float, int, float, float, float]],
    terrain: TerrainProvider,
    clear_zones: list[ClearZone],
    out_png: Path,
) -> None:
    """Render 3-panel visual verification plot: BD ORTHO, landcover mask, and zoomed instances."""
    out_png.parent.mkdir(parents=True, exist_ok=True)
    extent = [terrain.x_min, terrain.x_max, terrain.y_min, terrain.y_max]
    # Places of the far area lie outside this picture.
    clear_zones = [
        cz
        for cz in clear_zones
        if extent[0] <= cz.east_m <= extent[1] and extent[2] <= cz.north_m <= extent[3]
    ]

    # Colorize class map
    h, w = class_map.shape
    color_mask = np.zeros((h, w, 3), dtype=np.uint8)
    for cid, rgb in CLASS_PALETTE_RGB.items():
        color_mask[class_map == cid] = rgb

    fig, axes = plt.subplots(1, 3, figsize=(20, 6.8), dpi=150)

    # Panel 1: BD ORTHO aerial image
    ax0 = axes[0]
    ax0.imshow(ortho_rgb_u8, extent=extent, origin="upper")
    ax0.set_title("1. IGN BD ORTHO 20 cm (Site Frame)")
    ax0.set_xlabel("East (m)")
    ax0.set_ylabel("North (m)")

    # Panel 2: Classified landcover mask
    ax1 = axes[1]
    ax1.imshow(color_mask, extent=extent, origin="upper")
    ax1.set_title("2. Aerial + DEM Landcover Classification")
    ax1.set_xlabel("East (m)")
    ax1.set_ylabel("North (m)")
    patches = [
        mpatches.Patch(
            color=tuple(c / 255.0 for c in CLASS_PALETTE_RGB[cid]),
            label=f"{cid}: {CLASS_NAMES[cid]}",
        )
        for cid in sorted(CLASS_NAMES)
    ]
    ax1.legend(handles=patches, loc="lower left", fontsize=7.5, framealpha=0.88)

    # Mark Launch 1875 & Landing 1876 on panels 0 and 1
    for ax in (ax0, ax1):
        for cz in clear_zones:
            circ = plt.Circle(
                (cz.east_m, cz.north_m),
                cz.radius_m,
                fill=False,
                edgecolor="yellow",
                linewidth=1.6,
            )
            ax.add_patch(circ)
            ax.plot(cz.east_m, cz.north_m, marker="x", color="red", markersize=7, mew=1.8)
            ax.annotate(
                cz.name,
                (cz.east_m, cz.north_m),
                xytext=(8, 8),
                textcoords="offset points",
                color="yellow",
                fontsize=8,
                fontweight="bold",
                bbox={"boxstyle": "round,pad=0.2", "fc": "black", "alpha": 0.55},
            )

    # Panel 3: Zoomed ridge + launch + landing view with sampled vegetation instances
    ax2 = axes[2]
    ax2.imshow(ortho_rgb_u8, extent=extent, origin="upper")
    cx = sum(cz.east_m for cz in clear_zones) / max(len(clear_zones), 1)
    cy = sum(cz.north_m for cz in clear_zones) / max(len(clear_zones), 1)
    zoom_x = (cx - 700.0, cx + 700.0)
    zoom_y = (cy - 700.0, cy + 700.0)
    ax2.set_xlim(zoom_x)
    ax2.set_ylim(zoom_y)
    ax2.set_title(f"3. Zoom: launch and landing (N={len(instances):,} instances)")
    ax2.set_xlabel("East (m)")
    ax2.set_ylabel("North (m)")

    inst_styles = {
        CLASS_DENSE_FOREST: ("#1b5e20", 7.0, "Dense forest"),
        CLASS_SCATTERED_TREES: ("#66bb6a", 5.5, "Scattered trees"),
        CLASS_GARRIGUE_SCRUB: ("#cddc39", 3.5, "Garrigue scrub"),
        CLASS_ROCK_OUTCROP: ("#ffab40", 5.0, "Rock outcrop"),
    }
    for cid, (col, sz, lbl) in inst_styles.items():
        pts = [
            (e, n)
            for (e, n, _u, c, _h, _r, _y) in instances
            if c == cid and zoom_x[0] <= e <= zoom_x[1] and zoom_y[0] <= n <= zoom_y[1]
        ]
        if pts:
            arr = np.asarray(pts)
            ax2.scatter(arr[:, 0], arr[:, 1], s=sz, c=col, alpha=0.75, linewidths=0, label=lbl)

    for cz in clear_zones:
        circ = plt.Circle(
            (cz.east_m, cz.north_m),
            cz.radius_m,
            fill=False,
            edgecolor="yellow",
            linewidth=2.0,
        )
        ax2.add_patch(circ)
        ax2.plot(cz.east_m, cz.north_m, marker="x", color="red", markersize=8, mew=2.0)

    ax2.legend(loc="lower left", fontsize=7.5, framealpha=0.88)

    fig.suptitle(
        f"{terrain.manifest.get('id', 'site')} — IGN BD ORTHO 20 cm vegetation pipeline",
        fontsize=12,
        fontweight="bold",
    )
    fig.tight_layout()
    fig.savefig(out_png, dpi=150)
    plt.close(fig)


def generate_site_vegetation(
    site_dir: Path = DEFAULT_REAL_SITE_DIR,
    *,
    ortho_overview_path: Path | None = None,
    grid_size_px: int = 2600,
    rng_seed: int = DEFAULT_VEG_RNG_SEED,
    max_instances: int = 100000,
    plot_png_path: Path | None = None,
    max_plant_height_m: float = MAX_PLANT_HEIGHT_M,
    vegetation: str = "provence",
) -> VegetationReport:
    """Run aerial-imagery landcover classification & deterministic vegetation instance export."""
    terrain = TerrainProvider.from_site_dir(site_dir, verify_checksums=True)
    ortho_path = ortho_overview_path or (site_dir / "terrain" / "ortho_overview.png")
    if not ortho_path.exists():
        raise FileNotFoundError(
            f"Missing site ortho image {ortho_path}. "
            "Run `uv run python -m tools.site_pipeline.ue_terrain` first."
        )

    with Image.open(ortho_path) as img:
        ortho_pil = img.convert("RGB")
        photo_luminance = np.asarray(img.convert("L"), dtype=np.float32)
        if ortho_pil.size != (grid_size_px, grid_size_px):
            ortho_pil = ortho_pil.resize((grid_size_px, grid_size_px), Image.Resampling.BILINEAR)
        ortho_rgb = np.asarray(ortho_pil, dtype=np.uint8)

    xs_1d = np.linspace(terrain.x_min, terrain.x_max, grid_size_px, dtype=np.float64)
    ys_1d = np.linspace(terrain.y_max, terrain.y_min, grid_size_px, dtype=np.float64)
    elev_m = sample_terrain_grid_vectorized(terrain, xs_1d, ys_1d)
    cell_size_m = (terrain.x_max - terrain.x_min) / max(grid_size_px - 1, 1)

    clear_zones = extract_clear_zones(terrain)
    class_map = classify_landcover_from_ortho_and_dem(
        ortho_rgb,
        elev_m,
        cell_size_m,
        x_min=terrain.x_min,
        x_max=terrain.x_max,
        y_min=terrain.y_min,
        y_max=terrain.y_max,
        clear_zones=clear_zones,
        vegetation=vegetation,
    )

    bounds = (terrain.x_min, terrain.x_max, terrain.y_min, terrain.y_max)
    canopy_path = canopy_height_path(site_dir)
    measured_plants = None
    if canopy_path.exists():
        with rasterio.open(canopy_path) as ds:
            canopy_m = ds.read(1)
        buildings = building_mask(canopy_m, class_map)
        class_map = refine_classes_with_canopy(class_map, canopy_m, buildings, clear_zones, bounds)
        measured_plants = plants_from_canopy(
            canopy_m,
            buildings,
            bounds=bounds,
            clear_zones=clear_zones,
            rng_seed=rng_seed,
            max_plants=max(max_instances - 1000, 0) if max_instances > 0 else canopy_m.size,
            max_height_m=max_plant_height_m,
        )

    instances = sample_vegetation_instances(
        class_map,
        terrain,
        clear_zones=clear_zones,
        rng_seed=rng_seed,
        max_instances=max_instances,
        photo_luminance=photo_luminance,
        measured_plants=measured_plants,
    )

    landcover_dir = site_dir / "landcover"
    landcover_dir.mkdir(parents=True, exist_ok=True)

    landcover_png = landcover_dir / "landcover_classes.png"
    Image.fromarray(class_map, mode="L").save(landcover_png, format="PNG")

    instances_csv = landcover_dir / "vegetation_instances.csv"
    lines = ["east_m,north_m,up_m,class_id,height_m,crown_radius_m,yaw_deg\n"]
    for east_m, north_m, up_m, cid, height_m, radius_m, yaw_deg in instances:
        lines.append(
            f"{east_m:.3f},{north_m:.3f},{up_m:.3f},{cid},"
            f"{height_m:.2f},{radius_m:.2f},{yaw_deg:.2f}\n"
        )
    instances_csv.write_bytes("".join(lines).encode("utf-8"))

    counts_by_class: dict[int, int] = {cid: 0 for cid in CLASS_NAMES}
    for inst in instances:
        counts_by_class[inst[3]] = counts_by_class.get(inst[3], 0) + 1

    total_px = float(class_map.size)
    pixel_fractions: dict[int, float] = {
        cid: round(float(np.count_nonzero(class_map == cid)) / total_px, 6) for cid in CLASS_NAMES
    }

    meta: dict[str, Any] = {
        "schema_version": 0,
        "site_id": terrain.manifest.get("id", "romaniere-barres-rouges"),
        "grid_size_px": [grid_size_px, grid_size_px],
        "resolution_m": round(cell_size_m, 4),
        "row_order": "north-to-south",
        "bounds_enu_m": {
            "x_min": terrain.x_min,
            "x_max": terrain.x_max,
            "y_min": terrain.y_min,
            "y_max": terrain.y_max,
        },
        "classes": {str(cid): name for cid, name in CLASS_NAMES.items()},
        "clear_zones": [
            {
                "name": cz.name,
                "east_m": round(cz.east_m, 3),
                "north_m": round(cz.north_m, 3),
                "radius_m": cz.radius_m,
            }
            for cz in clear_zones
        ],
        "rng_seed": rng_seed,
        "total_instances": len(instances),
        "instance_counts_by_class": {str(k): v for k, v in counts_by_class.items()},
        "pixel_fractions_by_class": {str(k): v for k, v in pixel_fractions.items()},
        "files": {
            "landcover_classes_png": {
                "file": "landcover/landcover_classes.png",
                "sha256": sha256_file(landcover_png),
            },
            "vegetation_instances_csv": {
                "file": "landcover/vegetation_instances.csv",
                "sha256": sha256_file(instances_csv),
            },
        },
        "provenance": {
            "ortho_attribution": IGN_ORTHO_ATTRIBUTION,
            "ortho_licence": IGN_ORTHO_LICENCE,
            "dem_source": terrain.manifest["layers"]["terrain"]["sources"],
            "plants": (
                "Crown tops and heights measured by IGN LiDAR HD MNH 0.5 m (Licence Ouverte v2.0); "
                "species are estimates"
                if measured_plants is not None
                else "Positions from the aerial photo; heights and crown radii are estimates"
            ),
            "method": (
                "Spectral RGB indices (ExG, GLI, VARI, saturation, local luminance texture) "
                "combined with 1 m terrain slope/elevation and FFVL launch/landing clear zones"
            ),
        },
    }
    meta_json = landcover_dir / "landcover_meta.json"
    meta_json.write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")

    if plot_png_path is not None:
        _render_verification_plot(
            ortho_rgb, class_map, instances, terrain, clear_zones, plot_png_path
        )

    return VegetationReport(
        site_dir=site_dir,
        landcover_png_path=landcover_png,
        instances_csv_path=instances_csv,
        meta_json_path=meta_json,
        plot_png_path=plot_png_path,
        grid_size_px=grid_size_px,
        total_instances=len(instances),
        counts_by_class=counts_by_class,
        pixel_fractions_by_class=pixel_fractions,
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Classify aerial ortho + DEM landcover and export vegetation instances (P1)"
    )
    parser.add_argument("--site-dir", type=Path, default=DEFAULT_REAL_SITE_DIR)
    parser.add_argument("--ortho-overview", type=Path, default=None)
    parser.add_argument("--grid-size", type=int, default=2600)
    parser.add_argument("--seed", type=int, default=DEFAULT_VEG_RNG_SEED)
    parser.add_argument("--max-instances", type=int, default=100000)
    parser.add_argument(
        "--plot",
        type=Path,
        default=Path(__file__).resolve().parents[2]
        / "build"
        / "demo"
        / "romaniere_ortho_vegetation.png",
    )
    parser.add_argument("--no-plot", action="store_true")
    args = parser.parse_args(argv)

    rep = generate_site_vegetation(
        site_dir=args.site_dir,
        ortho_overview_path=args.ortho_overview,
        grid_size_px=args.grid_size,
        rng_seed=args.seed,
        max_instances=args.max_instances,
        plot_png_path=None if args.no_plot else args.plot,
    )
    print(f"Landcover mask: {rep.landcover_png_path} ({rep.grid_size_px}x{rep.grid_size_px})")
    print(f"Vegetation instances: {rep.instances_csv_path} (total={rep.total_instances:,})")
    for cid in sorted(CLASS_NAMES):
        frac = rep.pixel_fractions_by_class[cid] * 100.0
        cnt = rep.counts_by_class[cid]
        print(f"  class {cid} ({CLASS_NAMES[cid]:18s}): {frac:5.1f}% area, {cnt:6,d} instances")
    if rep.plot_png_path is not None:
        print(f"Verification plot: {rep.plot_png_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
