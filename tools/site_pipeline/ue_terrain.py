"""Export Unreal Engine 5 Landscape-ready 16-bit heightmap, metadata, and BD ORTHO textures (P1).

Generates under `<site_dir>/terrain/` (git-ignored, locally regenerated):
1. `ue_landscape_heightmap.png`:
   - 16-bit grayscale PNG, default 4033x4033 (32x32 components, 2x2 sections/comp, 63 quads/section)
   - North-to-south (row 0 = y_max = +2600 m, col 0 = x_min = -2600 m)
   - Exact UE default ZScale=100.0 encoding:
     h_u16 = round(clamp(z_m, 0.0, 511.9921875) * 128.0)  (0.78125 cm / step)
   - UE Landscape transform (conventions.md §5: X_UE=+100x, Y_UE=-100y, Z_UE=+100z):
     location_cm = [-260000.0, -260000.0, 25600.0]
     scale_cm    = [128.96825396825398, 128.96825396825398, 100.0]
2. `ortho_overview.png`:
   - RGB PNG (default 4096x4096) covering exact site bounds [-2600, +2600] north-to-south,
     aligned 1:1 with the heightmap UV bounds.
3. `ortho_tiles/ortho_<tx>_<ty>.png`:
   - High-resolution 20 cm/px RGB PNG tiles (default 8x8 grid of 650 m x 650 m = 3250x3250 px)
     in the local site frame, north-to-south.
4. `ue_terrain_meta.json`:
   - Complete UE Landscape & ortho metadata, SHA-256 checksums, and verified height parity metrics
     against `TerrainProvider` (matching `libwindsim::HeightmapTerrain`).
"""

from __future__ import annotations

import argparse
import json
import math
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image
from rasterio.crs import CRS
from rasterio.transform import from_bounds
from rasterio.warp import Resampling, reproject

from tools.site_pipeline.acquire_ortho import (
    DEFAULT_ORTHO_SOURCES_MANIFEST,
    IGN_ORTHO_ATTRIBUTION,
    IGN_ORTHO_LICENCE,
    default_ortho_data_dir,
)
from tools.site_pipeline.resample_site import DEFAULT_REAL_SITE_DIR
from tools.site_pipeline.terrain import TerrainProvider, sha256_file

# UE Landscape default Z encoding constants (ZScale = 100.0 -> 0.78125 cm / u16 step)
UE_Z_SCALE_CM = 100.0
UE_Z_STEPS_PER_M = 128.0
UE_Z_ZERO_M = 0.0
UE_Z_MAX_M = 512.0
UE_Z_CLAMP_MAX_M = 65535.0 / UE_Z_STEPS_PER_M  # 511.9921875 m
UE_Z_ORIGIN_CM = 32768.0 * (UE_Z_SCALE_CM / UE_Z_STEPS_PER_M)  # 25600.0 cm = 256.0 m


@dataclass(frozen=True)
class UeLandscapeSpec:
    """Valid Unreal Engine Landscape grid specification."""

    components_x: int = 32
    components_y: int = 32
    sections_per_component: int = 2
    quads_per_section: int = 63

    @property
    def width_px(self) -> int:
        return self.components_x * self.sections_per_component * self.quads_per_section + 1

    @property
    def height_px(self) -> int:
        return self.components_y * self.sections_per_component * self.quads_per_section + 1


@dataclass(frozen=True)
class HeightParityMetrics:
    """Quantitative comparison between UE Landscape 16-bit heightmap and TerrainProvider."""

    vertex_max_abs_err_m: float
    vertex_rmse_m: float
    interior_max_abs_err_m: float
    interior_rmse_m: float
    sample_count: int


@dataclass(frozen=True)
class UeTerrainReport:
    """Summary of UE Landscape heightmap & ortho export."""

    site_dir: Path
    heightmap_path: Path
    meta_path: Path
    ortho_overview_path: Path | None
    num_ortho_tiles: int
    width_px: int
    height_px: int
    min_elevation_m: float
    max_elevation_m: float
    parity: HeightParityMetrics


def ue_z_scale_for(max_elevation_m: float) -> float:
    """Smallest Landscape ZScale (100, 200, 400...) that holds the site without clipping.

    ZScale 100 reaches 512 m in 0.8 cm steps, and each doubling doubles both.
    """
    z_scale = UE_Z_SCALE_CM
    while max_elevation_m > UE_Z_CLAMP_MAX_M * z_scale / UE_Z_SCALE_CM:
        z_scale *= 2.0
    return z_scale


def encode_ue_height_u16(z_m: np.ndarray, z_scale_cm: float = UE_Z_SCALE_CM) -> np.ndarray:
    """Encode orthometric height (m) to UE 16-bit unsigned heightmap values."""
    steps_per_m = UE_Z_STEPS_PER_M * UE_Z_SCALE_CM / z_scale_cm
    raw = np.clip(np.asarray(z_m, dtype=np.float64) * steps_per_m, 0.0, 65535.0)
    return np.rint(raw).astype(np.uint16)


def decode_ue_height_m(h_u16: np.ndarray, z_scale_cm: float = UE_Z_SCALE_CM) -> np.ndarray:
    """Decode UE 16-bit heightmap values back to orthometric height (m)."""
    steps_per_m = UE_Z_STEPS_PER_M * UE_Z_SCALE_CM / z_scale_cm
    return np.asarray(h_u16, dtype=np.float64) / steps_per_m


def sample_terrain_grid_vectorized(
    terrain: TerrainProvider,
    xs_1d: np.ndarray,
    ys_1d_north_to_south: np.ndarray,
) -> np.ndarray:
    """Vectorized NW-SE triangle diagonal terrain sampling matching TerrainTile.sample exactly.

    Returns float64 array of shape (len(ys_1d_north_to_south), len(xs_1d)).
    """
    xs = np.asarray(xs_1d, dtype=np.float64)
    ys = np.asarray(ys_1d_north_to_south, dtype=np.float64)
    out = np.full((ys.size, xs.size), np.nan, dtype=np.float64)

    for tile in reversed(terrain.tiles):  # The finest tiles come first in the list and must win
        col_mask = (xs >= tile.x_min) & (xs <= tile.x_max)
        row_mask = (ys >= tile.y_min) & (ys <= tile.y_max)
        if not np.any(col_mask) or not np.any(row_mask):
            continue

        tx = xs[col_mask]
        ty = ys[row_mask]

        fx = (tx - tile.x_min) / tile.cell_size_m
        fy = (ty - tile.y_min) / tile.cell_size_m

        col0 = np.clip(np.floor(fx).astype(np.int64), 0, tile.nx - 2)
        iy0 = np.clip(np.floor(fy).astype(np.int64), 0, tile.ny - 2)

        u = (fx - col0)[None, :]  # (1, W)
        v = (fy - iy0)[:, None]  # (H, 1)

        row_south = (tile.ny - 1) - iy0
        row_north = row_south - 1

        # Broadcast indices (H, W)
        rs = row_south[:, None]
        rn = row_north[:, None]
        c0 = col0[None, :]
        c1 = c0 + 1

        scale = tile.height_scale_m
        offset = tile.height_offset_m
        h_sw = tile.data_u16[rs, c0].astype(np.float64) * scale + offset
        h_se = tile.data_u16[rs, c1].astype(np.float64) * scale + offset
        h_nw = tile.data_u16[rn, c0].astype(np.float64) * scale + offset
        h_ne = tile.data_u16[rn, c1].astype(np.float64) * scale + offset

        lower = (u + v) <= 1.0
        h_lower = h_sw + u * (h_se - h_sw) + v * (h_nw - h_sw)
        h_upper = h_ne + (1.0 - u) * (h_nw - h_ne) + (1.0 - v) * (h_se - h_ne)
        patch = np.where(lower, h_lower, h_upper)

        row_idx = np.flatnonzero(row_mask)
        col_idx = np.flatnonzero(col_mask)
        out[np.ix_(row_idx, col_idx)] = patch

    if np.isnan(out).any():
        missing = int(np.isnan(out).sum())
        raise ValueError(f"Vectorized terrain sampling left {missing} out-of-bounds pixels")
    return out


def verify_ue_height_parity(
    terrain: TerrainProvider,
    heightmap_png: Path,
    *,
    interior_grid_n: int = 41,
    z_scale_cm: float = UE_Z_SCALE_CM,
) -> HeightParityMetrics:
    """Verify height parity between the exported 16-bit UE Landscape PNG and TerrainProvider."""
    with Image.open(heightmap_png) as img:
        h_u16 = np.asarray(img, dtype=np.uint16)

    ny, nx = h_u16.shape
    h_m = decode_ue_height_m(h_u16, z_scale_cm)

    x_min, x_max = terrain.x_min, terrain.x_max
    y_min, y_max = terrain.y_min, terrain.y_max
    dx = (x_max - x_min) / (nx - 1)
    dy = (y_max - y_min) / (ny - 1)

    # 1. Exact vertex parity check on a stride-sampled subgrid of vertices
    stride = max(1, (nx - 1) // 64)
    v_cols = np.arange(0, nx, stride)
    v_rows = np.arange(0, ny, stride)
    v_diffs: list[float] = []
    for r in v_rows:
        y = y_max - r * dy
        for c in v_cols:
            x = x_min + c * dx
            z_ref = terrain.sample(float(x), float(y)).height_m
            v_diffs.append(float(h_m[r, c]) - z_ref)

    v_arr = np.asarray(v_diffs, dtype=np.float64)

    # 2. Interior bilinear-interpolated parity check across the site (including non-vertex points)
    xs_int = np.linspace(x_min + 0.37 * dx, x_max - 0.37 * dx, interior_grid_n)
    ys_int = np.linspace(y_min + 0.41 * dy, y_max - 0.41 * dy, interior_grid_n)
    int_diffs: list[float] = []
    for y in ys_int:
        rf = (y_max - float(y)) / dy
        r0 = min(max(int(math.floor(rf)), 0), ny - 2)
        dr = rf - r0
        for x in xs_int:
            cf = (float(x) - x_min) / dx
            c0 = min(max(int(math.floor(cf)), 0), nx - 2)
            dc = cf - c0
            z_ue = (
                h_m[r0, c0] * (1.0 - dc) * (1.0 - dr)
                + h_m[r0, c0 + 1] * dc * (1.0 - dr)
                + h_m[r0 + 1, c0] * (1.0 - dc) * dr
                + h_m[r0 + 1, c0 + 1] * dc * dr
            )
            z_ref = terrain.sample(float(x), float(y)).height_m
            int_diffs.append(float(z_ue) - z_ref)

    i_arr = np.asarray(int_diffs, dtype=np.float64)
    return HeightParityMetrics(
        vertex_max_abs_err_m=float(np.max(np.abs(v_arr))),
        vertex_rmse_m=float(np.sqrt(np.mean(v_arr * v_arr))),
        interior_max_abs_err_m=float(np.max(np.abs(i_arr))),
        interior_rmse_m=float(np.sqrt(np.mean(i_arr * i_arr))),
        sample_count=int(v_arr.size + i_arr.size),
    )


def _reproject_ortho_patch(
    source_entries: list[dict[str, Any]],
    ortho_data_dir: Path,
    dst_crs: CRS,
    x_min: float,
    x_max: float,
    y_min: float,
    y_max: float,
    out_w: int,
    out_h: int,
    site_frame: Any,
) -> np.ndarray:
    """Reproject overlapping EPSG:2154 ortho tiles into a local site-frame RGB uint8 array."""
    # Compute L93 bounding box of the destination patch with a small margin
    corners_l93 = [
        site_frame.local_to_lambert93(cx, cy, 0.0) for cx in (x_min, x_max) for cy in (y_min, y_max)
    ]
    margin_m = 40.0
    req_e0 = min(c[0] for c in corners_l93) - margin_m
    req_e1 = max(c[0] for c in corners_l93) + margin_m
    req_n0 = min(c[1] for c in corners_l93) - margin_m
    req_n1 = max(c[1] for c in corners_l93) + margin_m

    overlapping = [
        entry
        for entry in source_entries
        if not (
            entry["bbox_epsg2154"][2] <= req_e0
            or entry["bbox_epsg2154"][0] >= req_e1
            or entry["bbox_epsg2154"][3] <= req_n0
            or entry["bbox_epsg2154"][1] >= req_n1
        )
    ]
    if not overlapping:
        raise ValueError(
            f"No source ortho tiles overlap site patch [{x_min},{x_max}]x[{y_min},{y_max}] "
            f"(L93 [{req_e0:.0f},{req_e1:.0f}]x[{req_n0:.0f},{req_n1:.0f}])"
        )

    res_m = float(overlapping[0]["resolution_m"])
    sub_e0 = min(float(e["bbox_epsg2154"][0]) for e in overlapping)
    sub_e1 = max(float(e["bbox_epsg2154"][2]) for e in overlapping)
    sub_n0 = min(float(e["bbox_epsg2154"][1]) for e in overlapping)
    sub_n1 = max(float(e["bbox_epsg2154"][3]) for e in overlapping)

    src_w = int(round((sub_e1 - sub_e0) / res_m))
    src_h = int(round((sub_n1 - sub_n0) / res_m))
    # Rasterio expects (bands, height, width)
    src_mosaic = np.zeros((3, src_h, src_w), dtype=np.uint8)

    for entry in overlapping:
        tile_path = ortho_data_dir / entry["name"]
        if not tile_path.exists():
            raise FileNotFoundError(
                f"Missing IGN BD ORTHO tile {tile_path}. "
                "Run `uv run python -m tools.site_pipeline.acquire_ortho` first."
            )
        e0, n0, e1, n1 = (float(v) for v in entry["bbox_epsg2154"])
        tw = int(entry["width_px"])
        th = int(entry["height_px"])
        col0 = int(round((e0 - sub_e0) / res_m))
        row0 = int(round((sub_n1 - n1) / res_m))
        with Image.open(tile_path) as img:
            rgb = np.asarray(img.convert("RGB"), dtype=np.uint8)
        src_mosaic[:, row0 : row0 + th, col0 : col0 + tw] = np.transpose(rgb, (2, 0, 1))

    src_transform = from_bounds(sub_e0, sub_n0, sub_e1, sub_n1, src_w, src_h)
    dst_transform = from_bounds(x_min, y_min, x_max, y_max, out_w, out_h)
    dst_rgb = np.zeros((3, out_h, out_w), dtype=np.uint8)

    reproject(
        source=src_mosaic,
        destination=dst_rgb,
        src_transform=src_transform,
        src_crs=CRS.from_epsg(2154),
        dst_transform=dst_transform,
        dst_crs=dst_crs,
        resampling=Resampling.bilinear,
    )
    return np.transpose(dst_rgb, (1, 2, 0))


def _places(terrain: TerrainProvider) -> dict[str, dict[str, float]]:
    """Launch and landing in the site frame, for the Unreal level generator (no pyproj there)."""
    overlay_rel = terrain.manifest.get("sports", {}).get("paragliding")
    if not overlay_rel:
        return {}
    overlay = json.loads((terrain.site_dir / overlay_rel).read_text(encoding="utf-8"))
    places: dict[str, dict[str, float]] = {}
    for key in ("launch", "landing"):
        east, north, _ = terrain.frame.wgs84_to_local(
            float(overlay[key]["lat_deg"]), float(overlay[key]["lon_deg"])
        )
        places[key] = {
            "east_m": round(east, 3),
            "north_m": round(north, 3),
            "up_m": round(terrain.height(east, north), 3),
        }
    return places


def export_ue_terrain_and_ortho(
    site_dir: Path = DEFAULT_REAL_SITE_DIR,
    *,
    ortho_data_dir: Path | None = None,
    ortho_sources_manifest: Path | None = DEFAULT_ORTHO_SOURCES_MANIFEST,
    landscape_spec: UeLandscapeSpec = UeLandscapeSpec(),
    overview_size_px: int = 4096,
    ortho_tile_grid: int = 8,
    ortho_tile_resolution_m: float = 0.20,
    skip_ortho: bool = False,
    skip_detail_tiles: bool = False,
) -> UeTerrainReport:
    """Export UE Landscape 16-bit heightmap, BD ORTHO textures, and ue_terrain_meta.json."""
    terrain = TerrainProvider.from_site_dir(site_dir, verify_checksums=True)
    terrain_dir = site_dir / "terrain"
    terrain_dir.mkdir(parents=True, exist_ok=True)

    width_px = landscape_spec.width_px
    height_px = landscape_spec.height_px
    xs_1d = np.linspace(terrain.x_min, terrain.x_max, width_px, dtype=np.float64)
    ys_1d = np.linspace(terrain.y_max, terrain.y_min, height_px, dtype=np.float64)

    heights_m = sample_terrain_grid_vectorized(terrain, xs_1d, ys_1d)
    min_elev = float(np.min(heights_m))
    max_elev = float(np.max(heights_m))
    if min_elev < UE_Z_ZERO_M:
        raise ValueError(f"Terrain at {min_elev:.2f} m is below the Landscape zero level")
    z_scale_cm = ue_z_scale_for(max_elev)
    z_factor = z_scale_cm / UE_Z_SCALE_CM

    h_u16 = encode_ue_height_u16(heights_m, z_scale_cm)
    heightmap_path = terrain_dir / "ue_landscape_heightmap.png"
    Image.fromarray(h_u16).save(heightmap_path, format="PNG")
    heightmap_sha = sha256_file(heightmap_path)

    parity = verify_ue_height_parity(terrain, heightmap_path, z_scale_cm=z_scale_cm)

    scale_x_cm = (terrain.x_max - terrain.x_min) * 100.0 / (width_px - 1)
    scale_y_cm = (terrain.y_max - terrain.y_min) * 100.0 / (height_px - 1)
    location_cm = [
        float(terrain.x_min * 100.0),
        float(-terrain.y_max * 100.0),
        float(UE_Z_ORIGIN_CM * z_factor),
    ]
    scale_cm = [float(scale_x_cm), float(scale_y_cm), float(z_scale_cm)]

    ortho_meta: dict[str, Any] | None = None
    overview_path: Path | None = None
    num_ortho_tiles = 0

    if not skip_ortho and ortho_sources_manifest is not None and ortho_sources_manifest.exists():
        o_dir = ortho_data_dir or default_ortho_data_dir()
        ortho_sources = json.loads(ortho_sources_manifest.read_text(encoding="utf-8"))
        source_entries = ortho_sources["files"]
        dst_crs = CRS.from_proj4(terrain.frame.proj4)

        tile_entries: list[dict[str, Any]] = []
        span_x = terrain.x_max - terrain.x_min
        span_y = terrain.y_max - terrain.y_min
        tile_span_x = span_x / ortho_tile_grid
        tile_span_y = span_y / ortho_tile_grid
        tile_w = int(round(tile_span_x / ortho_tile_resolution_m))
        tile_h = int(round(tile_span_y / ortho_tile_resolution_m))

        overview_tile_px = overview_size_px // ortho_tile_grid
        if overview_tile_px * ortho_tile_grid != overview_size_px:
            raise ValueError(
                f"overview_size_px ({overview_size_px}) must be divisible by "
                f"ortho_tile_grid ({ortho_tile_grid})"
            )
        overview_img = np.zeros((overview_size_px, overview_size_px, 3), dtype=np.uint8)

        tiles_dir = terrain_dir / "ortho_tiles"
        if not skip_detail_tiles:
            tiles_dir.mkdir(parents=True, exist_ok=True)

        # Build tile-by-tile (low RAM, exact 20 cm detail + stitched overview)
        for ty in range(ortho_tile_grid):
            for tx in range(ortho_tile_grid):
                tx_min = terrain.x_min + tx * tile_span_x
                tx_max = tx_min + tile_span_x
                ty_min = terrain.y_min + ty * tile_span_y
                ty_max = ty_min + tile_span_y

                out_w = overview_tile_px if skip_detail_tiles else tile_w
                out_h = overview_tile_px if skip_detail_tiles else tile_h
                patch_rgb = _reproject_ortho_patch(
                    source_entries,
                    o_dir,
                    dst_crs,
                    tx_min,
                    tx_max,
                    ty_min,
                    ty_max,
                    out_w,
                    out_h,
                    terrain.frame,
                )

                patch_pil = Image.fromarray(patch_rgb, mode="RGB")
                if not skip_detail_tiles:
                    rel_tile = f"terrain/ortho_tiles/ortho_{tx}_{ty}.png"
                    tile_file = site_dir / rel_tile
                    patch_pil.save(tile_file, format="PNG", compress_level=1)
                    tile_entries.append(
                        {
                            "tx": tx,
                            "ty": ty,
                            "file": rel_tile,
                            "width_px": tile_w,
                            "height_px": tile_h,
                            "x_min": float(tx_min),
                            "x_max": float(tx_max),
                            "y_min": float(ty_min),
                            "y_max": float(ty_max),
                            "sha256": sha256_file(tile_file),
                        }
                    )
                    thumb = np.asarray(
                        patch_pil.resize(
                            (overview_tile_px, overview_tile_px), Image.Resampling.LANCZOS
                        ),
                        dtype=np.uint8,
                    )
                else:
                    thumb = patch_rgb

                # ty=0 is south -> bottom of north-to-south overview image
                ov_row0 = (ortho_tile_grid - 1 - ty) * overview_tile_px
                ov_col0 = tx * overview_tile_px
                overview_img[
                    ov_row0 : ov_row0 + overview_tile_px,
                    ov_col0 : ov_col0 + overview_tile_px,
                    :,
                ] = thumb

        overview_path = terrain_dir / "ortho_overview.png"
        Image.fromarray(overview_img, mode="RGB").save(
            overview_path, format="PNG", compress_level=3
        )
        num_ortho_tiles = len(tile_entries)

        ortho_meta = {
            "overview_file": "terrain/ortho_overview.png",
            "overview_sha256": sha256_file(overview_path),
            "overview_size_px": [overview_size_px, overview_size_px],
            "detail_tiles_dir": "terrain/ortho_tiles",
            "tile_grid": [ortho_tile_grid, ortho_tile_grid],
            "tile_resolution_m": float(ortho_tile_resolution_m),
            "tile_size_px": [tile_w, tile_h],
            "tiles": tile_entries,
            "uv_mapping": (
                "u = (east_m - x_min) / (x_max - x_min), "
                "v = (y_max - north_m) / (y_max - y_min); "
                "row 0 = north (y_max), col 0 = west (x_min)"
            ),
            "attribution": ortho_sources.get("attribution", IGN_ORTHO_ATTRIBUTION),
            "licence": ortho_sources.get("licence", IGN_ORTHO_LICENCE),
        }

    meta: dict[str, Any] = {
        "schema_version": 0,
        "site_id": terrain.manifest.get("id", "romaniere-barres-rouges"),
        "heightmap_file": "terrain/ue_landscape_heightmap.png",
        "heightmap_sha256": heightmap_sha,
        "width_px": width_px,
        "height_px": height_px,
        "landscape_components": [landscape_spec.components_x, landscape_spec.components_y],
        "sections_per_component": landscape_spec.sections_per_component,
        "quads_per_section": landscape_spec.quads_per_section,
        "row_order": "north-to-south",
        "bounds_enu_m": {
            "x_min": terrain.x_min,
            "x_max": terrain.x_max,
            "y_min": terrain.y_min,
            "y_max": terrain.y_max,
        },
        "elevation_m": {
            "min_m": round(min_elev, 4),
            "max_m": round(max_elev, 4),
            "z_zero_m": UE_Z_ZERO_M,
            "z_max_m": UE_Z_MAX_M * z_factor,
            "step_m": z_factor / UE_Z_STEPS_PER_M,
            "encoding": (
                f"h_u16 = round(clamp(z_m, 0.0, {UE_Z_CLAMP_MAX_M * z_factor}) "
                f"* {UE_Z_STEPS_PER_M / z_factor})"
            ),
        },
        "ue_transform": {
            "location_cm": location_cm,
            "scale_cm": scale_cm,
            "rotation_deg": [0.0, 0.0, 0.0],
            "axes_mapping": "X_UE=+100*east_m, Y_UE=-100*north_m, Z_UE=+100*up_m",
        },
        "height_parity": {
            "vertex_max_abs_err_m": round(parity.vertex_max_abs_err_m, 6),
            "vertex_rmse_m": round(parity.vertex_rmse_m, 6),
            "interior_max_abs_err_m": round(parity.interior_max_abs_err_m, 6),
            "interior_rmse_m": round(parity.interior_rmse_m, 6),
            "sample_count": parity.sample_count,
        },
        "ortho": ortho_meta,
        "places": _places(terrain),
    }

    meta_path = terrain_dir / "ue_terrain_meta.json"
    meta_path.write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")

    return UeTerrainReport(
        site_dir=site_dir,
        heightmap_path=heightmap_path,
        meta_path=meta_path,
        ortho_overview_path=overview_path,
        num_ortho_tiles=num_ortho_tiles,
        width_px=width_px,
        height_px=height_px,
        min_elevation_m=min_elev,
        max_elevation_m=max_elev,
        parity=parity,
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Export UE Landscape heightmap, BD ORTHO textures, and ue_terrain_meta.json"
    )
    parser.add_argument("--site-dir", type=Path, default=DEFAULT_REAL_SITE_DIR)
    parser.add_argument("--ortho-data-dir", type=Path, default=None)
    parser.add_argument("--ortho-manifest", type=Path, default=DEFAULT_ORTHO_SOURCES_MANIFEST)
    parser.add_argument("--overview-size", type=int, default=4096)
    parser.add_argument("--ortho-tile-grid", type=int, default=8)
    parser.add_argument("--skip-ortho", action="store_true")
    parser.add_argument("--skip-detail-tiles", action="store_true")
    args = parser.parse_args(argv)

    rep = export_ue_terrain_and_ortho(
        site_dir=args.site_dir,
        ortho_data_dir=args.ortho_data_dir,
        ortho_sources_manifest=args.ortho_manifest,
        overview_size_px=args.overview_size,
        ortho_tile_grid=args.ortho_tile_grid,
        skip_ortho=args.skip_ortho,
        skip_detail_tiles=args.skip_detail_tiles,
    )
    print(f"UE Landscape heightmap: {rep.heightmap_path} ({rep.width_px}x{rep.height_px})")
    print(f"Elevation: {rep.min_elevation_m:.2f} .. {rep.max_elevation_m:.2f} m")
    print(
        f"Height parity vs HeightmapTerrain: "
        f"vertex max={rep.parity.vertex_max_abs_err_m * 100:.3f} cm, "
        f"vertex RMSE={rep.parity.vertex_rmse_m * 100:.3f} cm, "
        f"interior RMSE={rep.parity.interior_rmse_m * 100:.3f} cm"
    )
    if rep.ortho_overview_path is not None:
        print(
            f"BD ORTHO overview: {rep.ortho_overview_path} "
            f"(+ {rep.num_ortho_tiles} high-res detail tiles)"
        )
    print(f"Metadata written: {rep.meta_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
