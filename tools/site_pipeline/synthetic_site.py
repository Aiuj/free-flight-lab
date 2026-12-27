"""Synthetic La Romanière ridge site generator (P0 E2 fixture).

Generates a realistic synthetic terrain around FFVL launch 1875 (43.7021, 4.9854, 251 m)
and landing 1876 (43.6958, 4.9867, 109 m) as 2x2 16-bit .r16 heightmap tiles,
manifest.json (schema v0), and sports/paragliding/overlay.json.
"""

from __future__ import annotations

import json
import math
from pathlib import Path

import numpy as np

from tools.site_pipeline.frames import (
    ROMANIERE_LANDING_FFVL_ALT_M,
    ROMANIERE_LANDING_LAT_DEG,
    ROMANIERE_LANDING_LON_DEG,
    ROMANIERE_LAUNCH_FFVL_ALT_M,
    ROMANIERE_LAUNCH_LAT_DEG,
    ROMANIERE_LAUNCH_LON_DEG,
    ROMANIERE_LAUNCH_SYRIDE_ALT_M,
    romaniere_site_frame,
)
from tools.site_pipeline.terrain import sha256_file

DEFAULT_SYNTHETIC_SITE_DIR = (
    Path(__file__).resolve().parents[2] / "tests" / "fixtures" / "sites" / "romaniere-synthetic"
)


def synthetic_romaniere_elevation(x_m: np.ndarray | float, y_m: np.ndarray | float) -> np.ndarray:
    """Analytic synthetic ridge model for La Romanière (Barres Rouges).

    Geometry:
    - Ridge crest runs roughly WSW-ENE along y_crest(x) = 35 + 0.08 * x.
    - South-facing windward slope (for southerly wind) descends smoothly from
      the crest (~259 m) through FFVL launch 1875 at (0, 0, ~251 m) down to
      the flat valley / landing meadow around FFVL 1876 (~109 m).
    - North-facing lee slope drops behind the crest toward ~145 m.
    - Gentle along-ridge relief provides realistic contours while keeping
      the launch elevation anchored at 251.0 m and the landing at 109.0 m.
    """
    x = np.asarray(x_m, dtype=np.float64)
    y = np.asarray(y_m, dtype=np.float64)

    # Distance perpendicular to the ridge crest (negative = south/windward, positive = north/lee)
    y_crest = 35.0 + 0.08 * x
    d = y - y_crest

    # Asymmetric ridge cross-section:
    # Steep south-facing slope (sigma_s = 190 m) and slightly gentler north lee slope (sigma_n = 260 m)
    sigma = np.where(d <= 0.0, 195.0, 250.0)
    ridge_amp = 149.0  # crest ~258 m above 109 m valley floor
    ridge = ridge_amp * np.exp(-0.5 * (d / sigma) ** 2)

    # Broad secondary back-valley shelf to the north (~35 m above south valley)
    north_shelf = 32.0 / (1.0 + np.exp(-(d - 160.0) / 85.0))

    # Subtle along-ridge spurs and gullies, damped near x=0, y=0 and landing
    spurs = 7.5 * np.sin(0.0045 * x) * np.exp(-0.5 * (d / 220.0) ** 2) + 4.0 * np.cos(
        0.009 * x + 0.4
    ) * np.exp(-0.5 * ((d + 120.0) / 140.0) ** 2)
    # Taper spurs out near launch (0, 0) so launch height stays cleanly at 251 m
    launch_dist2 = x * x + y * y
    spurs = spurs * (1.0 - np.exp(-launch_dist2 / (180.0**2)))

    base = 109.0 + ridge + north_shelf + spurs

    # Calibrate launch exact height at (0, 0):
    # At (0, 0), d = -35, sigma = 195 -> ridge = 149 * exp(-0.5*(35/195)^2) ≈ 146.615
    # north_shelf(d=-35) ≈ 32 / (1 + exp(195/85)) ≈ 2.927
    # Total ≈ 109 + 146.615 + 2.927 = 258.54; subtract small Gaussian bowl of ~7.54 m
    # or adjust crest offset so launch (0,0) is 251.0 m while crest 35 m north is ~259 m!
    launch_at_zero = (
        109.0
        + ridge_amp * math.exp(-0.5 * (-35.0 / 195.0) ** 2)
        + 32.0 / (1.0 + math.exp(-(-35.0 - 160.0) / 85.0))
    )
    launch_correction = (ROMANIERE_LAUNCH_FFVL_ALT_M - launch_at_zero) * np.exp(
        -launch_dist2 / (65.0**2)
    )
    z = base + launch_correction

    # Flatten a smooth landing meadow around FFVL 1876 (~x=105, y=-700) to 109.0 m
    frame = romaniere_site_frame()
    land_x, land_y, _ = frame.wgs84_to_local(
        ROMANIERE_LANDING_LAT_DEG, ROMANIERE_LANDING_LON_DEG, 0.0
    )
    land_dist2 = (x - land_x) ** 2 + (y - land_y) ** 2
    meadow_blend = np.exp(-land_dist2 / (150.0**2))
    z = z * (1.0 - meadow_blend) + ROMANIERE_LANDING_FFVL_ALT_M * meadow_blend

    return z


def generate_synthetic_romaniere_site(
    out_dir: Path | str = DEFAULT_SYNTHETIC_SITE_DIR,
    half_extent_m: float = 1200.0,
    cell_size_m: float = 10.0,
    height_scale_m: float = 0.01,
    height_offset_m: float = 0.0,
) -> Path:
    """Generate the synthetic La Romanière site directory (2x2 .r16 tiles + manifest + overlay)."""
    site_dir = Path(out_dir)
    terrain_dir = site_dir / "terrain"
    overlay_dir = site_dir / "sports" / "paragliding"
    terrain_dir.mkdir(parents=True, exist_ok=True)
    overlay_dir.mkdir(parents=True, exist_ok=True)

    frame = romaniere_site_frame()

    # 2x2 tile grid covering [-half_extent_m, +half_extent_m] in both x and y.
    # Adjacent tiles share their boundary row/column so interpolation across seams is exact.
    x_edges = [-half_extent_m, 0.0, half_extent_m]
    y_edges = [-half_extent_m, 0.0, half_extent_m]

    tile_entries: list[dict[str, object]] = []
    for ty in range(2):
        for tx in range(2):
            tx_min, tx_max = x_edges[tx], x_edges[tx + 1]
            ty_min, ty_max = y_edges[ty], y_edges[ty + 1]
            nx = int(round((tx_max - tx_min) / cell_size_m)) + 1
            ny = int(round((ty_max - ty_min) / cell_size_m)) + 1

            xs = np.linspace(tx_min, tx_max, nx)
            # Row 0 is north (ty_max), row ny-1 is south (ty_min)
            ys_north_to_south = np.linspace(ty_max, ty_min, ny)
            xx, yy = np.meshgrid(xs, ys_north_to_south)
            zz = synthetic_romaniere_elevation(xx, yy)

            quantized = np.rint((zz - height_offset_m) / height_scale_m)
            quantized = np.clip(quantized, 0, 65535).astype("<u2")

            rel_path = f"terrain/t_{tx}_{ty}.r16"
            tile_file = site_dir / rel_path
            quantized.tofile(tile_file)

            tile_entries.append(
                {
                    "file": rel_path,
                    "nx": nx,
                    "ny": ny,
                    "x_min": tx_min,
                    "x_max": tx_max,
                    "y_min": ty_min,
                    "y_max": ty_max,
                    "sha256": sha256_file(tile_file),
                }
            )

    overlay = {
        "schema_version": 0,
        "sport_id": "paragliding",
        "site_id": "romaniere-synthetic",
        "generator": "synthetic",
        "start_modes": ["airborne"],
        "excluded_ffvl_records": [432, 1159],
        "launch": {
            "name": "La Romaniere - Barres Rouges (FFVL 1875, synthetic terrain)",
            "ffvl_id": 1875,
            "lat_deg": ROMANIERE_LAUNCH_LAT_DEG,
            "lon_deg": ROMANIERE_LAUNCH_LON_DEG,
            "elevation_ffvl_m": ROMANIERE_LAUNCH_FFVL_ALT_M,
            "elevation_syride_m": ROMANIERE_LAUNCH_SYRIDE_ALT_M,
            "elevation_note": "FFVL lists 251 m; Syride lists 260 m. Pilot confirmation pending (P0 E3).",
            "flyable_wind_from_deg": [160.0, 180.0, 200.0],
        },
        "landing": {
            "name": "La Romaniere - Atterrissage (FFVL 1876, synthetic terrain)",
            "ffvl_id": 1876,
            "lat_deg": ROMANIERE_LANDING_LAT_DEG,
            "lon_deg": ROMANIERE_LANDING_LON_DEG,
            "elevation_ffvl_m": ROMANIERE_LANDING_FFVL_ALT_M,
        },
    }
    overlay_path = overlay_dir / "overlay.json"
    overlay_path.write_text(json.dumps(overlay, indent=2) + "\n", encoding="utf-8")

    manifest = {
        "schema_version": 0,
        "id": "romaniere-synthetic",
        "version": "0.1.0",
        "generator": "synthetic",
        "origin": {
            "lat_deg": frame.origin_lat_deg,
            "lon_deg": frame.origin_lon_deg,
            "height_m": frame.origin_height_m,
        },
        "frame": {
            "horizontal": frame.proj4,
            "vertical_datum": "EPSG:5720 (NGF-IGN69)",
            "axes": "x east, y north, z up",
            "units": "m",
        },
        "bounds_m": {
            "x_min": -half_extent_m,
            "x_max": half_extent_m,
            "y_min": -half_extent_m,
            "y_max": half_extent_m,
        },
        "layers": {
            "terrain": {
                "format": "heightmap-u16-tiles",
                "cell_size_m": cell_size_m,
                "height_scale_m": height_scale_m,
                "height_offset_m": height_offset_m,
                "row_order": "north-to-south",
                "triangle_diagonal": "nw-se",
                "tiles": tile_entries,
                "sources": [
                    {
                        "dataset": "Synthetic La Romaniere ridge (analytic P0 CI fixture)",
                        "edition": "synthetic-v0",
                        "licence": "Project internal synthetic fixture",
                        "files": [],
                    }
                ],
                "resampling": "analytic-direct",
            }
        },
        "sports": {"paragliding": "sports/paragliding/overlay.json"},
    }
    manifest_path = site_dir / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return site_dir


if __name__ == "__main__":
    out = generate_synthetic_romaniere_site()
    print(f"Generated synthetic site at {out}")
