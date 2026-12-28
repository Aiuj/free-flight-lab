"""Build the country around a site: far terrain, photo, lake, horizon and forests (ADR-0022).

Runs after the detailed square exists (`build_site`). Writes, git-ignored:
- `terrain/far_<bx>_<by>.r16`: 5 m ground tiles, added to `manifest.json` after the 1 m ones
- `terrain/far_landscape_heightmap.png`, `far_meta.json`, `far_ortho_tiles/`: a second Unreal
  Landscape. It dips below the detailed square, so that its edge closes the gap between both.
- `terrain/horizon.r16` and `horizon_photo.png`: a light mesh of the mountains out to the skyline
- `terrain/lake.json`: water surface as squares, with the river that the lake backs up into
- `terrain/landmarks.json`: bridge and campsite near a landing
- `landcover/far_classes.png`: land cover of the whole area, for the thermals and ground material
- `landcover/forest.bin`: every tree of the area in cells that the game loads around the pilot

Redo only the water, its bed and the landmarks of a built site:
    uv run python -m tools.site_pipeline.far --site <id>
"""

from __future__ import annotations

import argparse
import json
import math
import struct
from pathlib import Path
from typing import Any

import numpy as np
import rasterio
from PIL import Image
from rasterio.crs import CRS
from rasterio.features import rasterize
from rasterio.transform import from_bounds, from_origin
from rasterio.warp import Resampling, reproject, transform_geom

from tools.site_pipeline.acquire_far import far_data_dir
from tools.site_pipeline.resample_site import (
    assemble_epsg2154_mosaic,
    canopy_height_path,
    height_scale_for,
)
from tools.site_pipeline.site_def import HALF_EXTENT_M, SiteDefinition, load_site
from tools.site_pipeline.terrain import TerrainProvider, sha256_file
from tools.site_pipeline.ue_terrain import (
    UE_Z_ORIGIN_CM,
    UE_Z_SCALE_CM,
    encode_ue_height_u16,
    sample_terrain_grid_vectorized,
    ue_z_scale_for,
)
from tools.site_pipeline.vegetation import (
    CLASS_WATER,
    DEFAULT_VEG_RNG_SEED,
    MIN_TREE_HEIGHT_M,
    classify_landcover_from_ortho_and_dem,
    extract_clear_zones,
    plants_from_canopy,
    refine_classes_with_canopy,
)

BLOCK_M = 2.0 * HALF_EXTENT_M
FAR_CELL_M = 5.0
FAR_LANDSCAPE_PX = 4033
FAR_CANOPY_CELL_M = 2.0
FAR_CLASS_CELL_M = 5.0
FAR_ORTHO_GRID = 8
FAR_ORTHO_TILE_PX = 2048
DIP_M = 40.0
SKIRT_M = 150.0
HORIZON_CELL_M = 208.0  # 100 cells across a far area of 20.8 km
HORIZON_REACH_M = (24000.0, 50000.0, 24000.0, 30000.0)  # beyond the far area: W, E, S, N
HORIZON_PHOTO_PX = 4096
LAKE_BED_M = 3.0
LAKE_NOISE_M = 0.2  # LiDAR echoes from waves reach this far above the drawn surface
LAKE_ABOVE_GROUND_M = 0.15  # The LiDAR ground of a lake is its surface
LAKE_CELL_M = 2.5
ARM_ABOVE_LAKE_M = 0.5  # Upstream the river rises. Its backwater ends this far above the lake
BRIDGE_WIDTH_M = 9.0  # estimate: a road of 6 m and two pavements
CAMP_SPACING_M = 13.0  # estimate, like every pitch
CAMP_MAX_SLOPE = 0.2
CAMP_TRUNK_GAP_M = 3.5
FOREST_CELL_M = 650.0
# Lowest plant kept outside the detailed square. Box and broom cover the heaths of the Verdon.
MIN_FAR_PLANT_M = {"haute-provence": 2.5}
DEFAULT_MIN_FAR_PLANT_M = 4.0

SPECIES_SHRUB, SPECIES_BROADLEAF, SPECIES_CONIFER = 0, 1, 2
_NO_STAND, _BROADLEAF, _CONIFER, _MIXED, _MOSTLY_BROADLEAF, _MOSTLY_CONIFER = range(6)


def _local_crs(site: SiteDefinition) -> CRS:
    return CRS.from_proj4(site.frame.proj4)


def _mosaic(site: SiteDefinition, sources: dict[str, Any], product: str):
    folder = far_data_dir(site)
    paths = [folder / f["name"] for f in sources["files"] if f["product"] == product]
    data, transform = assemble_epsg2154_mosaic(paths)
    data[data < -90.0] = np.nan
    return data, transform


def _warp(site, data, transform, bounds, shape, how, fill=np.nan) -> np.ndarray:
    """Reproject a Lambert-93 raster onto pixels whose centres span `bounds` inclusively."""
    x0, x1, y0, y1 = bounds
    ny, nx = shape
    hx, hy = 0.5 * (x1 - x0) / (nx - 1), 0.5 * (y1 - y0) / (ny - 1)
    out = np.full(shape, fill, dtype=np.float32)
    reproject(
        data,
        out,
        src_transform=transform,
        src_crs=CRS.from_epsg(2154),
        src_nodata=np.nan,
        dst_transform=from_bounds(x0 - hx, y0 - hy, x1 + hx, y1 + hy, nx, ny),
        dst_crs=_local_crs(site),
        dst_nodata=fill,
        resampling=how,
        num_threads=8,
    )
    return out


def _outlines(site: SiteDefinition, name: str) -> list[tuple[dict, dict]]:
    """(geometry in the site frame, properties) of the features of a GeoJSON file."""
    path = far_data_dir(site) / f"{name}.geojson"
    if not path.exists():
        return []
    crs = _local_crs(site)
    features = json.loads(path.read_text(encoding="utf-8"))["features"]
    shapes = transform_geom(CRS.from_epsg(2154), crs, [f["geometry"] for f in features])
    return [(g, f["properties"]) for g, f in zip(shapes, features, strict=True)]


def _burn(shapes, bounds, cell_m: float, dtype: str = "uint8", *, touched=False) -> np.ndarray:
    x0, x1, y0, y1 = bounds
    size = (round((y1 - y0) / cell_m), round((x1 - x0) / cell_m))
    if not shapes:
        return np.zeros(size, dtype=dtype)
    return rasterize(
        shapes,
        out_shape=size,
        transform=from_origin(x0, y1, cell_m, cell_m),
        dtype=dtype,
        all_touched=touched,
    )


def _around(bounds, cell_m: float) -> tuple[float, float, float, float]:
    """Outer edges of pixels whose centres span `bounds`."""
    h = 0.5 * cell_m
    return (bounds[0] - h, bounds[1] + h, bounds[2] - h, bounds[3] + h)


def forest_kind(code_tfv: str) -> int:
    """Broadleaf, conifer or mixed stand from the BD Foret V2 type code."""
    if code_tfv.startswith(("FF1", "FO1")):
        return _BROADLEAF
    if code_tfv.startswith(("FF2", "FO2")):
        return _CONIFER
    if code_tfv.startswith(("FF3", "FO3", "FF0", "FO0")):
        return _MIXED
    return _NO_STAND


def stand_kind(code_tfv: str, vegetation: str) -> int:
    """`forest_kind`, and in Haute-Provence also which side leads a mixed closed stand."""
    if vegetation == "haute-provence":
        if code_tfv.startswith("FF31"):
            return _MOSTLY_BROADLEAF
        if code_tfv.startswith("FF32"):
            return _MOSTLY_CONIFER
    return forest_kind(code_tfv)


def conifer_share(kind: np.ndarray, ground_m: np.ndarray, vegetation: str = "alpine") -> np.ndarray:
    """Share of conifers in a stand. Outside mapped stands it grows with altitude (estimate).

    In Haute-Provence downy oak holds the low slopes and Scots pine spreads over the old pastures.
    """
    shares = [0.25, 0.45, 0.65, 0.75] if vegetation == "haute-provence" else [0.06, 0.15, 0.65, 0.9]
    outside = np.interp(ground_m, [500.0, 900.0, 1400.0, 1700.0], shares)
    return np.select(
        [
            kind == _BROADLEAF,
            kind == _CONIFER,
            kind == _MIXED,
            kind == _MOSTLY_BROADLEAF,
            kind == _MOSTLY_CONIFER,
        ],
        [0.07, 0.93, 0.5, 0.3, 0.7],
        default=outside,
    )


def _write_ground(site, terrain: TerrainProvider, sources) -> TerrainProvider:
    """5 m tiles of every block except the detailed one, listed after the detailed tiles."""
    x0, x1, y0, y1 = bounds = site.far.bounds
    n = round((x1 - x0) / FAR_CELL_M) + 1
    data, transform = _mosaic(site, sources, "mnt")
    grid = _warp(site, data, transform, bounds, (n, n), Resampling.cubic)
    del data
    # A laser gets few echoes from water, so the model of a lake has gaps and false depths.
    lake = _burn(
        [(g, 1) for g, _ in _outlines(site, "lake")], _around(bounds, FAR_CELL_M), FAR_CELL_M
    )
    if lake.any():
        grid[lake.astype(bool)] = np.nanmedian(grid[lake.astype(bool)])
    holes = int(np.isnan(grid).sum())
    if holes:
        raise SystemExit(f"LiDAR HD leaves {holes} holes in the far area of {site.id}")
    # Same heights as the detailed square along its edge.
    i0 = round((-HALF_EXTENT_M - x0) / FAR_CELL_M)
    r0 = round((y1 - HALF_EXTENT_M) / FAR_CELL_M)
    k = round(BLOCK_M / FAR_CELL_M) + 1
    axis = np.linspace(-HALF_EXTENT_M, HALF_EXTENT_M, k)
    grid[r0 : r0 + k, i0 : i0 + k] = sample_terrain_grid_vectorized(terrain, axis, axis[::-1])

    scale = height_scale_for(float(grid.max()))
    u16 = np.clip(np.rint(grid.astype(np.float64) / scale), 0, 65535).astype("<u2")
    entries = []
    blocks = site.far.blocks_west + site.far.blocks_east + 1
    for by in range(blocks):
        for bx in range(blocks):
            if (bx, by) == (site.far.blocks_west, site.far.blocks_south):
                continue
            c, r = bx * (k - 1), (blocks - 1 - by) * (k - 1)
            rel = f"terrain/far_{bx}_{by}.r16"
            u16[r : r + k, c : c + k].tofile(terrain.site_dir / rel)
            west, south = x0 + bx * BLOCK_M, y0 + by * BLOCK_M
            entries.append(
                {
                    "file": rel,
                    "nx": k,
                    "ny": k,
                    "x_min": west,
                    "x_max": west + BLOCK_M,
                    "y_min": south,
                    "y_max": south + BLOCK_M,
                    "cell_size_m": FAR_CELL_M,
                    "height_scale_m": scale,
                    "height_offset_m": 0.0,
                    "sha256": sha256_file(terrain.site_dir / rel),
                }
            )
    path = terrain.site_dir / "manifest.json"
    manifest = json.loads(path.read_text(encoding="utf-8"))
    layer = manifest["layers"]["terrain"]
    layer["tiles"] = [
        t for t in layer["tiles"] if not t["file"].startswith("terrain/far_")
    ] + entries
    layer["sources"] = [s for s in layer["sources"] if s["dataset"] != sources["dataset"]] + [
        {
            "dataset": sources["dataset"],
            "acquired": sources["acquired_utc"],
            "licence": sources["licence"],
            "files": [
                {"name": f["name"], "sha256": f["sha256"]}
                for f in sources["files"]
                if f["product"] == "mnt"
            ],
        }
    ]
    manifest["far_bounds_m"] = {"x_min": x0, "x_max": x1, "y_min": y0, "y_max": y1}
    path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return TerrainProvider.from_site_dir(terrain.site_dir)


def _inner_lake(site, n: int, bounds) -> np.ndarray:
    """Vertices of a landscape in the lake and at least two cells from its shore."""
    x0, x1, _, _ = bounds
    cell = (x1 - x0) / (n - 1)
    shapes = [(g, 1) for g, _ in _outlines(site, "lake")]
    if not shapes:
        return np.zeros((n, n), dtype=bool)
    lake = _burn(shapes, _around(bounds, cell), cell).astype(bool)
    for _ in range(2):
        p = np.pad(lake, 1)
        lake = lake & p[:-2, 1:-1] & p[2:, 1:-1] & p[1:-1, :-2] & p[1:-1, 2:]
    return lake


def _lake_surface(site, terrain: TerrainProvider) -> float | None:
    """Drawn height of the water. None without a lake."""
    shapes = [(g, 1) for g, _ in _outlines(site, "lake")]
    if not shapes:
        return None
    rows, cols = np.nonzero(_burn(shapes, site.far.bounds, LAKE_CELL_M))
    pick = np.linspace(0, rows.size - 1, 4000).astype(np.int64)
    x = site.far.bounds[0] + (cols[pick] + 0.5) * LAKE_CELL_M
    y = site.far.bounds[3] - (rows[pick] + 0.5) * LAKE_CELL_M
    return float(np.median(_heights(terrain, x, y))) + LAKE_ABOVE_GROUND_M


def backwater(river: np.ndarray, ground_m: np.ndarray, surface_m: float) -> np.ndarray:
    """Cells of a river that the lake reaches: those hardly higher than its surface."""
    return river.astype(bool) & (ground_m < surface_m + ARM_ABOVE_LAKE_M)


def _arm_bed(site, z: np.ndarray, bounds, surface_m: float | None) -> np.ndarray:
    """Lower the drawn bed of the backwater, one cell away from its banks."""
    shapes = [(g, 1) for g, _ in _outlines(site, "lake_arm")]
    if not shapes or surface_m is None:
        return z
    cell = (bounds[1] - bounds[0]) / (z.shape[0] - 1)
    river = np.pad(_burn(shapes, _around(bounds, cell), cell).astype(bool), 1)
    inner = (
        river[1:-1, 1:-1] & river[:-2, 1:-1] & river[2:, 1:-1] & river[1:-1, :-2] & river[1:-1, 2:]
    )
    return np.where(backwater(inner, z, surface_m), np.minimum(z, surface_m - LAKE_BED_M), z)


def _places(site, terrain: TerrainProvider) -> dict[str, Any]:
    """Launches and landings with their ground, the main ones first."""
    out: dict[str, Any] = {"launches": [], "landings": []}
    for key, spots in (
        ("launches", (site.launch, *site.launches)),
        ("landings", (site.landing, *site.landings)),
    ):
        for p in spots:
            e, n, _ = site.frame.wgs84_to_local(float(p["lat_deg"]), float(p["lon_deg"]))
            place = {
                "name": p.get("short_name", p["name"]),
                "east_m": round(e, 2),
                "north_m": round(n, 2),
                "up_m": round(terrain.height(round(e, 2), round(n, 2)), 3),
            }
            place |= {k: p[k] for k in ("heading_deg", "wind_from_deg") if k in p}
            out[key].append(place)
    return out


def _write_landscape(site, terrain: TerrainProvider) -> dict[str, Any]:
    x0, x1, y0, y1 = site.far.bounds
    n = FAR_LANDSCAPE_PX
    xs, ys = np.linspace(x0, x1, n), np.linspace(y1, y0, n)
    z = sample_terrain_grid_vectorized(terrain, xs, ys)
    inside = np.outer(np.abs(ys) < HALF_EXTENT_M - 0.01, np.abs(xs) < HALF_EXTENT_M - 0.01)
    z = np.where(inside, z - DIP_M, z)
    # The water is a mesh of its own. Keep the bed out of its way, away from the shore.
    z = np.where(_inner_lake(site, n, site.far.bounds), z - LAKE_BED_M, z)
    z = np.where(inside, z, _arm_bed(site, z, site.far.bounds, _lake_surface(site, terrain)))
    z[[0, -1], :] -= SKIRT_M
    z[:, [0, -1]] -= SKIRT_M
    z = np.maximum(z, 0.0)
    z_scale = ue_z_scale_for(float(z.max()))
    rel = "terrain/far_landscape_heightmap.png"
    Image.fromarray(encode_ue_height_u16(z, z_scale)).save(terrain.site_dir / rel)
    cell_cm = (x1 - x0) * 100.0 / (n - 1)
    return {
        "heightmap_file": rel,
        "width_px": n,
        "height_px": n,
        "sections_per_component": 2,
        "quads_per_section": 63,
        "ue_transform": {
            "location_cm": [x0 * 100.0, -y1 * 100.0, UE_Z_ORIGIN_CM * z_scale / UE_Z_SCALE_CM],
            "scale_cm": [cell_cm, cell_cm, z_scale],
        },
    }


def _lower_detailed_bed(site, terrain: TerrainProvider, surface_m: float) -> None:
    """Keep the drawn bed of the detailed square under the water too. Beaches above it stay."""
    meta_path = terrain.site_dir / "terrain" / "ue_terrain_meta.json"
    meta = json.loads(meta_path.read_text(encoding="utf-8"))
    n = meta["width_px"]
    detail = (-HALF_EXTENT_M, HALF_EXTENT_M, -HALF_EXTENT_M, HALF_EXTENT_M)
    wet = _inner_lake(site, n, detail)
    if not wet.any() and not site.far.lake_arm:
        return
    axis = np.linspace(-HALF_EXTENT_M, HALF_EXTENT_M, n)
    z = sample_terrain_grid_vectorized(terrain, axis, axis[::-1])
    z = np.where(wet & (z < surface_m + LAKE_NOISE_M), z - LAKE_BED_M, z)
    z = _arm_bed(site, z, detail, surface_m)
    path = terrain.site_dir / meta["heightmap_file"]
    Image.fromarray(encode_ue_height_u16(z, meta["ue_transform"]["scale_cm"][2])).save(path)
    meta["heightmap_sha256"] = sha256_file(path)
    meta["lake_bed_lowered_m"] = LAKE_BED_M
    meta_path.write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")


def _photo_patch(site, sources, product: str, bounds, shape) -> np.ndarray:
    """RGB photo of `bounds` (outer pixel edges) from the Lambert-93 JPEG tiles that touch it."""
    x0, x1, y0, y1 = bounds
    pts = [site.frame.local_to_lambert93(x, y) for x in (x0, x1) for y in (y0, y1)]
    e0, e1 = min(p[0] for p in pts) - 50, max(p[0] for p in pts) + 50
    n0, n1 = min(p[1] for p in pts) - 50, max(p[1] for p in pts) + 50
    out = np.zeros((3, *shape), dtype=np.uint8)
    Image.MAX_IMAGE_PIXELS = None
    tiles = [
        f
        for f in sources["files"]
        if f["product"] == product
        and f["bbox_epsg2154"][0] < e1
        and f["bbox_epsg2154"][2] > e0
        and f["bbox_epsg2154"][1] < n1
        and f["bbox_epsg2154"][3] > n0
    ]
    res = tiles[0]["resolution_m"]
    we, wn = min(f["bbox_epsg2154"][0] for f in tiles), max(f["bbox_epsg2154"][3] for f in tiles)
    width = round((max(f["bbox_epsg2154"][2] for f in tiles) - we) / res)
    height = round((wn - min(f["bbox_epsg2154"][1] for f in tiles)) / res)
    src = np.zeros((3, height, width), dtype=np.uint8)
    for f in tiles:
        c, r = round((f["bbox_epsg2154"][0] - we) / res), round((wn - f["bbox_epsg2154"][3]) / res)
        with Image.open(far_data_dir(site) / f["name"]) as img:
            rgb = np.asarray(img.convert("RGB")).transpose(2, 0, 1)
        src[:, r : r + rgb.shape[1], c : c + rgb.shape[2]] = rgb
    reproject(
        src,
        out,
        src_transform=from_origin(we, wn, res, res),
        src_crs=CRS.from_epsg(2154),
        dst_transform=from_bounds(x0, y0, x1, y1, shape[1], shape[0]),
        dst_crs=_local_crs(site),
        resampling=Resampling.average if (x1 - x0) / shape[1] > 1.5 * res else Resampling.bilinear,
        num_threads=8,
    )
    return out.transpose(1, 2, 0)


def _write_photo(site, site_dir: Path, sources, class_px: int) -> np.ndarray:
    """Photo tiles for Unreal. Returns the whole photo at the land cover resolution."""
    x0, x1, y0, y1 = site.far.bounds
    folder = site_dir / "terrain" / "far_ortho_tiles"
    folder.mkdir(parents=True, exist_ok=True)
    span = (x1 - x0) / FAR_ORTHO_GRID
    thumb = class_px // FAR_ORTHO_GRID
    small = np.zeros((class_px, class_px, 3), dtype=np.uint8)
    for ty in range(FAR_ORTHO_GRID):
        for tx in range(FAR_ORTHO_GRID):
            west, south = x0 + tx * span, y0 + ty * span
            rgb = _photo_patch(
                site,
                sources,
                "photo",
                (west, west + span, south, south + span),
                (FAR_ORTHO_TILE_PX, FAR_ORTHO_TILE_PX),
            )
            img = Image.fromarray(rgb)
            img.save(folder / f"ortho_{tx}_{ty}.png", compress_level=1)
            r = (FAR_ORTHO_GRID - 1 - ty) * thumb
            small[r : r + thumb, tx * thumb : (tx + 1) * thumb] = np.asarray(
                img.resize((thumb, thumb), Image.Resampling.BOX)
            )
    return small


def _write_horizon(site, terrain: TerrainProvider, sources, photo: np.ndarray) -> dict[str, Any]:
    fx0, fx1, fy0, fy1 = site.far.bounds
    west, east, south, north = (
        math.floor(d / HORIZON_CELL_M) * HORIZON_CELL_M for d in HORIZON_REACH_M
    )
    x0, x1, y0, y1 = bounds = (fx0 - west, fx1 + east, fy0 - south, fy1 + north)
    nx, ny = round((x1 - x0) / HORIZON_CELL_M) + 1, round((y1 - y0) / HORIZON_CELL_M) + 1
    data, transform = _mosaic(site, sources, "horizon")
    z = _warp(site, data, transform, bounds, (ny, nx), Resampling.average)
    z = np.where(np.isnan(z), np.nanmin(z), z)
    xs, ys = np.linspace(x0, x1, nx), np.linspace(y1, y0, ny)
    inside = np.outer((ys > fy0 + 1) & (ys < fy1 - 1), (xs > fx0 + 1) & (xs < fx1 - 1))
    z = np.where(inside, np.maximum(z - 300.0, 0.0), z)
    (terrain.site_dir / "terrain" / "horizon.r16").write_bytes(
        np.clip(np.rint(z / 0.1), 0, 65535).astype("<u2").tobytes()
    )
    # Square, so that Unreal can make mips. The pixels are not.
    size = HORIZON_PHOTO_PX
    rgb = _photo_patch(site, sources, "horizon_photo", bounds, (size, size))
    # The distant photo comes from satellites and is darker. Match it to the aerial one where both
    # exist, so that no colour step shows at the edge.
    px, py = (x1 - x0) / size, (y1 - y0) / size
    c0, c1 = round((fx0 - x0) / px), round((fx1 - x0) / px)
    r0, r1 = round((y1 - fy1) / py), round((y1 - fy0) / py)
    ours, wanted = rgb[r0:r1, c0:c1].reshape(-1, 3), photo.reshape(-1, 3)
    levels = np.linspace(2, 98, 25)
    out = np.empty_like(rgb)
    for ch in range(3):
        lut = np.interp(
            np.arange(256),
            np.concatenate([[0], np.maximum.accumulate(np.percentile(ours[:, ch], levels)), [255]]),
            np.concatenate([[0], np.percentile(wanted[:, ch], levels), [255]]),
        )
        out[..., ch] = lut[rgb[..., ch]].astype(np.uint8)
    Image.fromarray(out).save(terrain.site_dir / "terrain" / "horizon_photo.png")
    return {
        "height_file": "terrain/horizon.r16",
        "photo_file": "terrain/horizon_photo.png",
        "nx": nx,
        "ny": ny,
        "cell_m": HORIZON_CELL_M,
        "x_min": x0,
        "y_max": y1,
        "height_scale_m": 0.1,
        "max_m": round(float(z.max()), 1),
    }


def water_squares(mask: np.ndarray, x_min: float, y_max: float, cell_m: float, top: int = 64):
    """Cover the true cells of a mask with as few aligned squares as possible: [east, north, size].

    `mask` runs north to south. Squares have their south-west corner at (east, north).
    """
    h, w = (math.ceil(s / top) * top for s in mask.shape)
    left = np.zeros((h, w), dtype=bool)
    left[: mask.shape[0], : mask.shape[1]] = mask
    out = []
    size = top
    while size >= 1:
        full = left.reshape(h // size, size, w // size, size).all(axis=(1, 3))
        for r, c in zip(*np.nonzero(full), strict=True):
            out.append([x_min + c * size * cell_m, y_max - (r + 1) * size * cell_m, size * cell_m])
        left &= ~np.kron(full, np.ones((size, size), dtype=bool))
        size //= 2
    return out


def _write_lake(site, terrain: TerrainProvider) -> tuple[dict[str, Any] | None, list]:
    shapes = [g for g, _ in _outlines(site, "lake")]
    if not shapes:
        return None, []
    cell = LAKE_CELL_M
    mask = _burn([(g, 1) for g in shapes], site.far.bounds, cell).astype(bool)
    x0, _, _, y1 = site.far.bounds
    surface = _lake_surface(site, terrain)
    level = surface - LAKE_ABOVE_GROUND_M
    river = _burn([(g, 1) for g, _ in _outlines(site, "lake_arm")], site.far.bounds, cell)
    rows, cols = np.nonzero(river)
    ground = _heights(terrain, x0 + (cols + 0.5) * cell, y1 - (rows + 0.5) * cell)
    reached = backwater(np.ones(rows.size), ground, surface)
    mask[rows[reached], cols[reached]] = True
    squares = water_squares(mask, x0, y1, cell)
    data = {
        "schema_version": 0,
        "name": site.far.lake,
        "level_m": round(level, 2),
        "surface_m": round(surface, 2),
        "area_km2": round(float(mask.sum()) * cell * cell / 1e6, 2),
        "squares_east_north_size_m": squares,
        "attribution": "IGN BD TOPO (outline), IGN LiDAR HD (level)",
    }
    (terrain.site_dir / "terrain" / "lake.json").write_text(json.dumps(data), encoding="utf-8")
    return data, shapes


def camp_pitches(inside, height, trunks: np.ndarray, bounds, seed: int = 1) -> list[list]:
    """[east, north, up, yaw_deg, kind] of tents (0), caravans (1) and mobile homes (2).

    A regular grid with some disorder, on gentle ground and between the trees. Estimates: the
    outline of the campsite is real, its pitches are not.
    """
    rng = np.random.default_rng(seed)
    x0, x1, y0, y1 = bounds
    out = []
    for y in np.arange(y0, y1, CAMP_SPACING_M):
        for x in np.arange(x0, x1, CAMP_SPACING_M):
            de, dn, yaw, kind = rng.random(4)
            e, n = x + 4.0 * de, y + 4.0 * dn
            if not inside(e, n):
                continue
            around = [height(e + a, n + b) for a, b in ((4, 0), (-4, 0), (0, 4), (0, -4))]
            if max(around) - min(around) > 8.0 * CAMP_MAX_SLOPE:
                continue
            if trunks.size and np.hypot(*(trunks - (e, n)).T).min() < CAMP_TRUNK_GAP_M:
                continue
            what = 0 if kind < 0.5 else 1 if kind < 0.8 else 2
            up, yaw_deg = min(around), 25.0 * (yaw - 0.5) + (90.0 if yaw > 0.7 else 0.0)
            out.append([round(float(v), 2) for v in (e, n, up, yaw_deg)] + [what])
    return out


def _trunks(path: Path, bounds) -> np.ndarray:
    """East and north of the trees of `forest.bin` within `bounds`."""
    data = path.read_bytes()
    _, nx, ny, x0, y0, cell = struct.unpack("<IIIfff", data[4:28])
    index = np.frombuffer(data, "<u4", nx * ny * 2, 28).reshape(-1, 2)
    xy = np.frombuffer(data, "<u2", -1, 28 + nx * ny * 8).reshape(-1, 6)[:, :2]
    k = np.repeat(np.arange(nx * ny), index[:, 1])
    east = x0 + (k % nx) * cell + xy[:, 0] / 65535 * cell
    north = y0 + (k // nx) * cell + xy[:, 1] / 65535 * cell
    keep = (east > bounds[0]) & (east < bounds[1]) & (north > bounds[2]) & (north < bounds[3])
    return np.column_stack([east[keep], north[keep]])


def _write_landmarks(site, terrain: TerrainProvider) -> dict[str, Any] | None:
    """Bridge and campsite of BD TOPO. Needs `forest.bin`."""
    bridges, camps = [], []
    source = far_data_dir(site) / "bridge.geojson"
    for (shape, props), raw in zip(
        _outlines(site, "bridge"),
        json.loads(source.read_text(encoding="utf-8"))["features"] if source.exists() else [],
        strict=True,
    ):
        line = [
            [round(p[0], 2), round(p[1], 2), round(q[2], 2)]
            for p, q in zip(shape["coordinates"], raw["geometry"]["coordinates"], strict=True)
        ]
        bridges.append({"name": props["toponyme"], "line": line, "width_m": BRIDGE_WIDTH_M})
    for shape, props in _outlines(site, "campsite"):
        points = np.array([p for part in shape["coordinates"] for p in part[0]])[:, :2]
        west, south = np.floor(points.min(axis=0)) - 1.0
        east, north = np.ceil(points.max(axis=0)) + 1.0
        box = (west, east, south, north)
        mask = _burn([(shape, 1)], box, 1.0)
        trunks = _trunks(terrain.site_dir / "landcover" / "forest.bin", box)
        pitches = camp_pitches(
            lambda e, n, m=mask, w=west, t=north: (
                0 <= int(t - n) < m.shape[0]
                and 0 <= int(e - w) < m.shape[1]
                and m[int(t - n), int(e - w)] > 0
            ),
            terrain.height,
            trunks,
            box,
        )
        camps.append({"name": props["toponyme"], "pitches_east_north_up_yaw_kind": pitches})
    if not bridges and not camps:
        return None
    data = {
        "schema_version": 0,
        "bridges": bridges,
        "campsites": camps,
        "note": "Places from IGN BD TOPO. Shapes and pitches are estimates",
    }
    (terrain.site_dir / "terrain" / "landmarks.json").write_text(json.dumps(data), encoding="utf-8")
    return {"file": "terrain/landmarks.json", "bridges": len(bridges), "campsites": len(camps)}


def write_forest(path: Path, bounds, plants: np.ndarray, cell_m: float = FOREST_CELL_M) -> None:
    """Plants grouped by cell. Columns: east, north, up, height, crown radius, species, yaw.

    Little-endian. Header: "WSFT", version, nx, ny (uint32), x_min, y_min, cell (float32). Then
    first and count (uint32) of each cell, rows from the south. Then 12 bytes for each plant:
    east and north in the cell (uint16, 1/65535 of it), up (uint16, 5 cm), height (uint8, 25 cm),
    crown radius (uint8, 5 cm), species (uint8), yaw (uint8, 1/256 turn), padding (uint16).
    """
    x0, x1, y0, y1 = bounds
    nx, ny = round((x1 - x0) / cell_m), round((y1 - y0) / cell_m)
    cx = np.clip(((plants[:, 0] - x0) / cell_m).astype(np.int64), 0, nx - 1)
    cy = np.clip(((plants[:, 1] - y0) / cell_m).astype(np.int64), 0, ny - 1)
    order = np.argsort(cy * nx + cx, kind="stable")
    p, cx, cy = plants[order], cx[order], cy[order]
    count = np.bincount(cy * nx + cx, minlength=nx * ny)
    index = np.empty((nx * ny, 2), dtype="<u4")
    index[:, 1] = count
    index[:, 0] = np.concatenate([[0], np.cumsum(count)[:-1]])
    rec = np.zeros(
        p.shape[0],
        dtype=[
            ("x", "<u2"),
            ("y", "<u2"),
            ("z", "<u2"),
            ("h", "u1"),
            ("r", "u1"),
            ("s", "u1"),
            ("a", "u1"),
            ("pad", "<u2"),
        ],
    )
    rec["x"] = np.clip(np.rint((p[:, 0] - x0 - cx * cell_m) / cell_m * 65535), 0, 65535)
    rec["y"] = np.clip(np.rint((p[:, 1] - y0 - cy * cell_m) / cell_m * 65535), 0, 65535)
    rec["z"] = np.clip(np.rint(p[:, 2] / 0.05), 0, 65535)
    rec["h"] = np.clip(np.rint(p[:, 3] / 0.25), 1, 255)
    rec["r"] = np.clip(np.rint(p[:, 4] / 0.05), 1, 255)
    rec["s"] = p[:, 5]
    rec["a"] = np.floor(p[:, 6] / 360.0 * 256.0).astype(np.int64) % 256
    path.write_bytes(
        b"WSFT"
        + struct.pack("<IIIfff", 1, nx, ny, x0, y0, cell_m)
        + index.tobytes()
        + rec.tobytes()
    )


def _pick(grid: np.ndarray, x: np.ndarray, y: np.ndarray, bounds) -> np.ndarray:
    """Value of a north-to-south grid at positions."""
    x0, x1, y0, y1 = bounds
    h, w = grid.shape[:2]
    c = np.clip(((x - x0) / (x1 - x0) * w).astype(np.int64), 0, w - 1)
    r = np.clip(((y1 - y) / (y1 - y0) * h).astype(np.int64), 0, h - 1)
    return grid[r, c]


def _write_cover_and_forest(site, terrain, sources, photo, lake_shapes) -> dict[str, Any]:
    bounds = site.far.bounds
    x0, x1, y0, y1 = bounds
    size = round((x1 - x0) / FAR_CANOPY_CELL_M)
    data, transform = _mosaic(site, sources, "mnh")
    half = 0.5 * FAR_CANOPY_CELL_M
    canopy = _warp(
        site,
        data,
        transform,
        (x0 + half, x1 - half, y0 + half, y1 - half),
        (size, size),
        Resampling.nearest,
        fill=0.0,
    )
    del data
    houses = [(g, 1) for g, _ in _outlines(site, "buildings")]
    water = [(g, 1) for g in lake_shapes]
    buildings = _burn(houses, bounds, FAR_CANOPY_CELL_M, touched=True).astype(bool)
    blocked = buildings | _burn(water, bounds, FAR_CANOPY_CELL_M).astype(bool)
    canopy = np.maximum(canopy, 0.0)
    canopy[canopy > site.max_plant_height_m] = 0.0

    n = photo.shape[0]
    cell = (x1 - x0) / n
    xs = np.linspace(x0 + cell / 2, x1 - cell / 2, n)
    ground = sample_terrain_grid_vectorized(
        terrain, xs, np.linspace(y1 - cell / 2, y0 + cell / 2, n)
    )
    zones = extract_clear_zones(terrain)
    classes = classify_landcover_from_ortho_and_dem(
        photo, ground, cell, x_min=x0, x_max=x1, y_min=y0, y_max=y1, vegetation=site.vegetation
    )
    classes = refine_classes_with_canopy(classes, canopy, buildings, zones, bounds)
    classes[_burn(water, bounds, cell).astype(bool)] = CLASS_WATER
    cover_dir = terrain.site_dir / "landcover"
    Image.fromarray(classes).save(cover_dir / "far_classes.png")

    # Trees: 1 m crowns in the detailed square, 2 m crowns around it.
    seed = DEFAULT_VEG_RNG_SEED
    detail = (-HALF_EXTENT_M, HALF_EXTENT_M, -HALF_EXTENT_M, HALF_EXTENT_M)
    with rasterio.open(canopy_height_path(terrain.site_dir)) as ds:
        fine = ds.read(1)
    fine_blocked = _burn(houses, detail, 1.0, touched=True) | _burn(water, detail, 1.0)
    limits = {"clear_zones": zones, "max_plants": 10**9, "max_height_m": site.max_plant_height_m}
    near = plants_from_canopy(
        fine, fine_blocked.astype(bool), bounds=detail, rng_seed=seed, min_height_m=1.2, **limits
    )
    hole = np.zeros_like(blocked)
    c0 = round((-HALF_EXTENT_M - x0) / FAR_CANOPY_CELL_M)
    r0 = round((y1 - HALF_EXTENT_M) / FAR_CANOPY_CELL_M)
    k = round(BLOCK_M / FAR_CANOPY_CELL_M)
    hole[r0 : r0 + k, c0 : c0 + k] = True
    around = plants_from_canopy(
        canopy,
        blocked | hole,
        bounds=bounds,
        rng_seed=seed + 1,
        min_height_m=MIN_FAR_PLANT_M.get(site.vegetation, DEFAULT_MIN_FAR_PLANT_M),
        **limits,
    )
    east, north, _, height, radius, yaw = np.array(near + around, dtype=np.float64).T

    stands = [(g, stand_kind(p["code_tfv"], site.vegetation)) for g, p in _outlines(site, "forest")]
    kind = _pick(_burn([s for s in stands if s[1]], bounds, 5.0), east, north, bounds)
    up = np.empty(east.size)
    for i in range(0, east.size, 200000):
        s = slice(i, i + 200000)
        up[s] = _heights(terrain, east[s], north[s])
    # In a mixed stand the darker crowns are the conifers.
    grey = np.asarray(photo, dtype=np.float32) @ np.array([0.3, 0.59, 0.11], dtype=np.float32)
    blurred = np.asarray(
        Image.fromarray(grey).resize((n // 16, n // 16), Image.Resampling.BOX).resize((n, n)),
        dtype=np.float32,
    )
    dark = np.clip((blurred - grey) / 60.0, -0.25, 0.25)
    share = conifer_share(kind, up, site.vegetation) + np.where(
        (kind == _BROADLEAF) | (kind == _CONIFER), 0.0, _pick(dark, east, north, bounds)
    )
    draw = np.random.default_rng(seed + 2).uniform(size=east.size)
    species = np.where(
        height < MIN_TREE_HEIGHT_M,
        SPECIES_SHRUB,
        np.where(draw < share, SPECIES_CONIFER, SPECIES_BROADLEAF),
    )
    # A spruce is slender. A Scots or black pine is wider, with its crown at the top.
    low, high = (0.14, 0.28) if site.vegetation == "haute-provence" else (0.08, 0.17)
    radius = np.where(
        species == SPECIES_CONIFER, np.clip(radius, low * height, high * height + 0.4), radius
    )
    path = cover_dir / "forest.bin"
    write_forest(path, bounds, np.stack([east, north, up, height, radius, species, yaw], axis=1))
    names = {SPECIES_SHRUB: "shrub", SPECIES_BROADLEAF: "broadleaf", SPECIES_CONIFER: "conifer"}
    return {
        "file": "landcover/forest.bin",
        "sha256": sha256_file(path),
        "plants": int(east.size),
        "species": {v: int((species == k).sum()) for k, v in names.items()},
        "note": "Tops and heights from LiDAR HD, stand types from BD Foret V2. Species are estimates",
    }


def _heights(terrain: TerrainProvider, x: np.ndarray, y: np.ndarray) -> np.ndarray:
    """Bilinear ground heights at scattered points, from the finest tile that holds each."""
    out = np.full(x.size, np.nan)
    for t in terrain.tiles:
        k = np.flatnonzero(
            np.isnan(out) & (x >= t.x_min) & (x <= t.x_max) & (y >= t.y_min) & (y <= t.y_max)
        )
        if not k.size:
            continue
        fx, fy = (x[k] - t.x_min) / t.cell_size_m, (t.y_max - y[k]) / t.cell_size_m
        c = np.minimum(fx.astype(np.int64), t.nx - 2)
        r = np.minimum(fy.astype(np.int64), t.ny - 2)
        u, v = fx - c, fy - r
        z = t.data_u16
        top = z[r, c] * (1 - u) + z[r, c + 1] * u
        low = z[r + 1, c] * (1 - u) + z[r + 1, c + 1] * u
        out[k] = (top * (1 - v) + low * v) * t.height_scale_m + t.height_offset_m
    return out


def _write_water(site, terrain: TerrainProvider, meta: dict[str, Any]) -> list:
    """Water surface and its bed. Returns the outlines of the lake."""
    lake, shapes = _write_lake(site, terrain)
    if lake:
        _lower_detailed_bed(site, terrain, lake["surface_m"])
        meta["lake"] = {
            "file": "terrain/lake.json",
            **{k: lake[k] for k in ("name", "level_m", "surface_m", "area_km2")},
        }
    return shapes


def refresh_landmarks(site: SiteDefinition) -> dict[str, Any]:
    """Water, its bed and the landmarks of a built site, without its photo and forests."""
    terrain = TerrainProvider.from_site_dir(site.package_dir, verify_checksums=False)
    path = site.package_dir / "terrain" / "far_meta.json"
    meta = json.loads(path.read_text(encoding="utf-8"))
    meta["landscape"] = _write_landscape(site, terrain)
    _write_water(site, terrain, meta)
    if landmarks := _write_landmarks(site, terrain):
        meta["landmarks"] = landmarks
    path.write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    return meta


def build_far(site: SiteDefinition, site_dir: Path) -> dict[str, Any]:
    """Everything beyond the detailed square. Needs `acquire_far` and the detailed build."""
    sources = json.loads(site.source_manifest("far").read_text(encoding="utf-8"))
    terrain = _write_ground(site, TerrainProvider.from_site_dir(site_dir), sources)
    print("  ground written", flush=True)
    meta: dict[str, Any] = {
        "schema_version": 0,
        "site_id": site.id,
        "name": site.name,
        "region": site.region,
        "lat_deg": site.launch["lat_deg"],
        "lon_deg": site.launch["lon_deg"],
        **_places(site, terrain),
    }
    if site.place:
        meta["place"] = site.place
    x0, x1, y0, y1 = site.far.bounds
    meta["bounds_enu_m"] = {"x_min": x0, "x_max": x1, "y_min": y0, "y_max": y1}
    meta["landscape"] = _write_landscape(site, terrain)
    photo = _write_photo(site, site_dir, sources, round((x1 - x0) / FAR_CLASS_CELL_M))
    print("  photo written", flush=True)
    meta["horizon"] = _write_horizon(site, terrain, sources, photo)
    shapes = _write_water(site, terrain, meta)
    print(f"  horizon and lake written, {meta.get('lake')}", flush=True)
    meta["forest"] = _write_cover_and_forest(site, terrain, sources, photo, shapes)
    if landmarks := _write_landmarks(site, terrain):
        meta["landmarks"] = landmarks
    (site_dir / "terrain" / "far_meta.json").write_text(
        json.dumps(meta, indent=2) + "\n", encoding="utf-8"
    )
    return meta


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Redo the water and landmarks of a built site")
    parser.add_argument("--site", required=True)
    meta = refresh_landmarks(load_site(parser.parse_args(argv).site))
    print(meta.get("lake"), meta.get("landmarks"))
    return 0


__all__ = ["build_far", "conifer_share", "forest_kind", "water_squares", "write_forest"]


if __name__ == "__main__":
    raise SystemExit(main())
