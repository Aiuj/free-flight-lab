"""Resample IGN elevation tiles (EPSG:2154) into the local site frame (P0-E2).

The ground comes from LiDAR HD 0.5 m when its tiles are present, else from RGE ALTI
(docs/decisions/0014-lidar-hd-terrain.md).

Outputs:
1. Local site directory (default `sites/romaniere-barres-rouges/`, git-ignored):
   - 4x4 grid of 16-bit `.r16` heightmap tiles (1 m cell size, NW-SE diagonal, north-to-south)
   - `manifest.json` (schema v0 with SHA-256 of every tile & source provenance)
   - `landcover/canopy_height.tif` (LiDAR HD only): highest object above ground in each 1 m cell
   - `sports/paragliding/overlay.json` (FFVL 1875/1876, Syride 260 m, excluded 432/1159)
2. WindNinja 20 m GeoTIFF (default `%WINDSIM_CACHE%\\windninja\\romaniere_20m.tif`):
   - Reprojected to UTM Zone 31N (`EPSG:32631`), float32, 20 m spacing, zero nodata.
"""

from __future__ import annotations

import argparse
import json
import math
import os
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np
import pyproj
import rasterio
from rasterio.crs import CRS
from rasterio.transform import from_bounds, from_origin
from rasterio.warp import Resampling, reproject

from tools.site_pipeline.acquire_ign import (
    DEFAULT_SOURCES_MANIFEST,
    default_data_dir,
)
from tools.site_pipeline.acquire_lidar import DEFAULT_LIDAR_MANIFEST, default_lidar_dir
from tools.site_pipeline.frames import SiteFrame
from tools.site_pipeline.site_def import HALF_EXTENT_M, SiteDefinition, load_site
from tools.site_pipeline.terrain import TerrainProvider, sha256_file

DEFAULT_REAL_SITE_DIR = Path(__file__).resolve().parents[2] / "sites" / "romaniere-barres-rouges"
HEIGHT_SCALES_M = (0.01, 0.05, 0.1)  # 16-bit steps, up to 655, 3276 and 6553 m


def height_scale_for(max_elevation_m: float) -> float:
    """Finest 16-bit height step that holds the highest point of the site without clipping."""
    for scale in HEIGHT_SCALES_M:
        if max_elevation_m <= 65535 * scale:
            return scale
    raise ValueError(f"Elevation {max_elevation_m:.0f} m exceeds the 16-bit terrain format")


def default_windninja_dem_path() -> Path:
    cache_root = Path(os.environ.get("WINDSIM_CACHE", r"D:\windsim\cache"))
    return cache_root / "windninja" / "romaniere_20m.tif"


@dataclass(frozen=True)
class ResampleReport:
    """Summary of E2 resampling and round-trip accuracy verification."""

    site_dir: Path
    windninja_dem_path: Path
    num_tiles: int
    cell_size_m: float
    height_scale_m: float
    min_elevation_m: float
    max_elevation_m: float
    max_horizontal_roundtrip_m: float
    max_vertical_diff_m: float
    rmse_vertical_diff_m: float
    windninja_shape: tuple[int, int]
    windninja_crs: str


def assemble_epsg2154_mosaic(
    tile_paths: list[Path],
) -> tuple[np.ndarray, rasterio.Affine]:
    """Assemble contiguous EPSG:2154 GeoTIFF tiles into a single north-to-south float32 array."""
    if not tile_paths:
        raise ValueError("No source GeoTIFF tiles provided")

    metas: list[tuple[Path, rasterio.coords.BoundingBox, int, int, float]] = []
    for p in tile_paths:
        with rasterio.open(p) as ds:
            res_x = abs(float(ds.transform.a))
            metas.append((p, ds.bounds, ds.width, ds.height, res_x))

    cell_m = metas[0][4]
    e_min = min(m[1].left for m in metas)
    e_max = max(m[1].right for m in metas)
    n_min = min(m[1].bottom for m in metas)
    n_max = max(m[1].top for m in metas)

    total_w = int(round((e_max - e_min) / cell_m))
    total_h = int(round((n_max - n_min) / cell_m))
    mosaic = np.full((total_h, total_w), np.nan, dtype=np.float32)

    for p, bounds, w, h, _ in metas:
        col0 = int(round((bounds.left - e_min) / cell_m))
        row0 = int(round((n_max - bounds.top) / cell_m))
        with rasterio.open(p) as ds:
            data = ds.read(1).astype(np.float32, copy=False)
            if ds.nodata is not None:
                data = np.where(data == ds.nodata, np.nan, data)
            mosaic[row0 : row0 + h, col0 : col0 + w] = data

    transform = from_origin(e_min, n_max, cell_m, cell_m)
    return mosaic, transform


# IGN's WMS-R serves the elevation from a WGS84G tile pyramid. Its finest level has cells of
# 360/2^23 degrees (about 4.77 m north by 3.46 m east at La Romaniere), enlarged to the requested
# 1 m pixels by nearest neighbour. See docs/decisions/0013-rge-alti-native-lattice.md.
IGN_PYRAMID_CELL_DEG = 360.0 / 2**23
IGN_PYRAMID_CRS = CRS.from_epsg(4171)
MIN_LATTICE_AGREEMENT = 0.97


def _lattice_step_agreement(
    mosaic: np.ndarray, transform: rasterio.Affine, to_geo: pyproj.Transformer
) -> float:
    """Fraction of neighbouring pixel pairs whose equality matches the IGN pyramid lattice.

    A block-enlarged raster changes value exactly where a lattice line passes between two pixels.
    A true 1 m raster changes value nearly everywhere, which gives a low agreement.
    """
    h, w = mosaic.shape
    rows, cols = np.meshgrid(
        np.linspace(0, h - 2, min(h - 1, 300), dtype=np.int64),
        np.arange(0, min(w - 1, 600), dtype=np.int64),
        indexing="ij",
    )

    def cell(r: np.ndarray, c: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        x = transform.c + (c + 0.5) * transform.a
        y = transform.f + (r + 0.5) * transform.e
        lon, lat = to_geo.transform(x, y)
        return np.floor(lon / IGN_PYRAMID_CELL_DEG), np.floor(lat / IGN_PYRAMID_CELL_DEG)

    lon0, lat0 = cell(rows, cols)
    agree: list[np.ndarray] = []
    for dr, dc in ((0, 1), (1, 0)):
        lon1, lat1 = cell(rows + dr, cols + dc)
        crosses = (lon0 != lon1) | (lat0 != lat1)
        changes = mosaic[rows, cols] != mosaic[rows + dr, cols + dc]
        agree.append(crosses == changes)
    return float(np.mean(agree))


def recover_native_samples(
    mosaic: np.ndarray, transform: rasterio.Affine
) -> tuple[np.ndarray, rasterio.Affine] | None:
    """Undo the nearest-neighbour enlargement of an IGN WMS-R elevation mosaic.

    Returns the native samples as a north-to-south EPSG:4171 raster, one pixel per lattice cell,
    or None when the mosaic is not block-enlarged and must be used as it is.
    """
    to_geo = pyproj.Transformer.from_crs(2154, 4171, always_xy=True)
    if _lattice_step_agreement(mosaic, transform, to_geo) < MIN_LATTICE_AGREEMENT:
        return None

    h, w = mosaic.shape
    e0, n0 = transform.c, transform.f
    e1, n1 = e0 + w * transform.a, n0 + h * transform.e
    west, south, east, north = to_geo.transform_bounds(e0, n1, e1, n0)
    d = IGN_PYRAMID_CELL_DEG
    i0, i1 = math.floor(west / d), math.ceil(east / d)
    j0, j1 = math.floor(south / d), math.ceil(north / d)

    # The pixel holding a cell's centre always lies inside that cell, because a cell spans at
    # least three pixels each way.
    lon, lat = np.meshgrid((np.arange(i0, i1) + 0.5) * d, (np.arange(j1 - 1, j0 - 1, -1) + 0.5) * d)
    x, y = to_geo.transform(lon, lat, direction="INVERSE")
    col = np.floor((x - e0) / transform.a).astype(np.int64)
    row = np.floor((y - n0) / transform.e).astype(np.int64)
    inside = (row >= 0) & (row < h) & (col >= 0) & (col < w)
    native = np.full(lon.shape, np.nan, dtype=np.float32)
    native[inside] = mosaic[row[inside], col[inside]]
    return native, from_origin(i0 * d, j1 * d, d, d)


def _bilinear_sample_grid(arr: np.ndarray, transform: rasterio.Affine, x: float, y: float) -> float:
    """Bilinearly sample a north-to-south raster at pixel-center coordinates."""
    inv = ~transform
    col_f, row_f = inv @ (x, y)
    # Pixel centers are at (col + 0.5, row + 0.5)
    c = col_f - 0.5
    r = row_f - 0.5
    c0 = int(math.floor(c))
    r0 = int(math.floor(r))
    dc = c - c0
    dr = r - r0
    h, w = arr.shape
    c0 = min(max(c0, 0), w - 2)
    r0 = min(max(r0, 0), h - 2)
    v00 = float(arr[r0, c0])
    v10 = float(arr[r0, c0 + 1])
    v01 = float(arr[r0 + 1, c0])
    v11 = float(arr[r0 + 1, c0 + 1])
    return (
        v00 * (1.0 - dc) * (1.0 - dr)
        + v10 * dc * (1.0 - dr)
        + v01 * (1.0 - dc) * dr
        + v11 * dc * dr
    )


def resample_from_mosaic(
    src_mosaic: np.ndarray,
    src_transform: rasterio.Affine,
    *,
    frame: SiteFrame | None = None,
    site_dir: Path = DEFAULT_REAL_SITE_DIR,
    windninja_dem_path: Path | None = None,
    site: SiteDefinition | None = None,
    site_id: str | None = None,
    half_extent_m: float = HALF_EXTENT_M,
    cell_size_m: float = 1.0,
    tiles_per_axis: int = 4,
    height_scale_m: float | None = None,
    height_offset_m: float = 0.0,
    windninja_res_m: float = 20.0,
    sources_metadata: dict[str, Any] | None = None,
) -> ResampleReport:
    """Reproject an EPSG:2154 float32 mosaic into local site `.r16` tiles + WindNinja GeoTIFF."""
    site = site or load_site()
    site_id = site_id or site.id
    site_frame = frame or site.frame
    wn_path = windninja_dem_path or default_windninja_dem_path()
    src_crs = CRS.from_epsg(2154)
    resampling, resampling_note = Resampling.bilinear, "bilinear from EPSG:2154"
    native = recover_native_samples(src_mosaic, src_transform)
    if native is not None:
        src_mosaic, src_transform = native
        src_crs = IGN_PYRAMID_CRS
        resampling = Resampling.cubic
        resampling_note = "cubic from native IGN pyramid samples (EPSG:4171, 360/2^23 deg)"
    elif src_transform.a < cell_size_m:
        # GDAL widens the kernel when it shrinks a raster, so this is a low-pass, not a point pick.
        resampling = Resampling.cubic
        resampling_note = f"anti-aliased cubic from EPSG:2154 {src_transform.a:g} m samples"
    dst_crs = CRS.from_proj4(site_frame.proj4)

    # Grid vertices span [-half_extent_m, +half_extent_m] inclusively at cell_size_m spacing.
    # For rasterio pixel-center alignment, pixel (0, 0) center is at (-half_extent, +half_extent),
    # so pixel outer bounds are expanded by 0.5 * cell_size_m on each side.
    n_total = int(round((2.0 * half_extent_m) / cell_size_m)) + 1
    half_px = 0.5 * cell_size_m
    dst_transform = from_bounds(
        -half_extent_m - half_px,
        -half_extent_m - half_px,
        half_extent_m + half_px,
        half_extent_m + half_px,
        n_total,
        n_total,
    )

    dst_grid = np.full((n_total, n_total), np.nan, dtype=np.float32)
    reproject(
        source=src_mosaic,
        destination=dst_grid,
        src_transform=src_transform,
        src_crs=src_crs,
        src_nodata=np.nan,
        dst_transform=dst_transform,
        dst_crs=dst_crs,
        dst_nodata=np.nan,
        resampling=resampling,
    )

    if np.isnan(dst_grid).any():
        nan_count = int(np.isnan(dst_grid).sum())
        raise ValueError(
            f"Resampled site grid contains {nan_count} NaN pixels; "
            f"reduce half_extent_m ({half_extent_m}) or expand source tiles."
        )

    min_elev = float(np.min(dst_grid))
    max_elev = float(np.max(dst_grid))
    if min_elev < height_offset_m:
        raise ValueError(f"Terrain at {min_elev:.1f} m is below the height offset")
    height_scale_m = height_scale_m or height_scale_for(max_elev - height_offset_m)

    # Write tiles_per_axis x tiles_per_axis overlapping 16-bit .r16 tiles
    terrain_dir = site_dir / "terrain"
    overlay_dir = site_dir / "sports" / "paragliding"
    terrain_dir.mkdir(parents=True, exist_ok=True)
    overlay_dir.mkdir(parents=True, exist_ok=True)

    cells_per_tile = (n_total - 1) // tiles_per_axis
    if cells_per_tile * tiles_per_axis != (n_total - 1):
        raise ValueError(
            f"(n_total - 1)={n_total - 1} must be divisible by tiles_per_axis={tiles_per_axis}"
        )

    quantized_full = np.clip(
        np.rint((dst_grid.astype(np.float64) - height_offset_m) / height_scale_m),
        0,
        65535,
    ).astype("<u2")

    tile_entries: list[dict[str, Any]] = []
    # Note: row 0 of quantized_full is north (+half_extent_m), row n_total-1 is south (-half_extent_m)
    for ty in range(tiles_per_axis):
        for tx in range(tiles_per_axis):
            c0 = tx * cells_per_tile
            c1 = c0 + cells_per_tile + 1  # inclusive shared border vertex

            # ty=0 is southmost tile, ty=tiles_per_axis-1 is northmost tile
            iy_south = ty * cells_per_tile
            iy_north = iy_south + cells_per_tile
            r_north = (n_total - 1) - iy_north
            r_south = (n_total - 1) - iy_south + 1  # slice end

            tile_u16 = quantized_full[r_north:r_south, c0:c1]
            tx_min = -half_extent_m + c0 * cell_size_m
            tx_max = -half_extent_m + (c1 - 1) * cell_size_m
            ty_min = -half_extent_m + iy_south * cell_size_m
            ty_max = -half_extent_m + iy_north * cell_size_m

            rel_path = f"terrain/t_{tx}_{ty}.r16"
            tile_file = site_dir / rel_path
            tile_u16.tofile(tile_file)

            tile_entries.append(
                {
                    "file": rel_path,
                    "nx": int(tile_u16.shape[1]),
                    "ny": int(tile_u16.shape[0]),
                    "x_min": float(tx_min),
                    "x_max": float(tx_max),
                    "y_min": float(ty_min),
                    "y_max": float(ty_max),
                    "sha256": sha256_file(tile_file),
                }
            )

    overlay = {
        "schema_version": 0,
        "sport_id": "paragliding",
        "site_id": site_id,
        "start_modes": ["airborne"],
        "excluded_ffvl_records": site.excluded_ffvl_records,
        "launch": site.launch,
        "landing": site.landing,
    }
    if site.launches or site.landings:
        overlay |= {"launches": site.launches, "landings": site.landings}
    (overlay_dir / "overlay.json").write_text(
        json.dumps(overlay, indent=2) + "\n", encoding="utf-8"
    )

    sources_list = []
    if sources_metadata is not None:
        sources_list.append(
            {
                "dataset": sources_metadata.get("dataset", "IGN RGE ALTI 1 m"),
                "edition": sources_metadata.get("edition", ""),
                "acquired": sources_metadata.get("acquired_utc", ""),
                "licence": sources_metadata.get("licence", ""),
                "files": [
                    {"name": f["name"], "sha256": f["sha256"]}
                    for f in sources_metadata.get("files", [])
                ],
            }
        )

    manifest = {
        "schema_version": 0,
        "id": site_id,
        "version": "0.1.0",
        "origin": {
            "lat_deg": site_frame.origin_lat_deg,
            "lon_deg": site_frame.origin_lon_deg,
            "height_m": site_frame.origin_height_m,
        },
        "frame": {
            "horizontal": site_frame.proj4,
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
                "sources": sources_list,
                "resampling": (
                    f"{resampling_note} via rasterio {rasterio.__version__} "
                    f"(GDAL {rasterio.__gdal_version__}), pyproj {pyproj.__version__}"
                ),
            }
        },
        "sports": {"paragliding": "sports/paragliding/overlay.json"},
    }
    (site_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    # Export WindNinja 20 m GeoTIFF in UTM Zone 31N (EPSG:32631)
    wn_epsg = 32601 + int((site_frame.origin_lon_deg + 180.0) // 6.0)  # northern UTM zone
    wn_crs = CRS.from_epsg(wn_epsg)
    to_utm = pyproj.Transformer.from_crs(
        pyproj.CRS.from_epsg(4326), pyproj.CRS.from_epsg(wn_epsg), always_xy=True
    )
    utm_cx, utm_cy = to_utm.transform(site_frame.origin_lon_deg, site_frame.origin_lat_deg)
    wn_n = int(round((2.0 * half_extent_m) / windninja_res_m))
    wn_half = 0.5 * wn_n * windninja_res_m
    wn_transform = from_bounds(
        utm_cx - wn_half,
        utm_cy - wn_half,
        utm_cx + wn_half,
        utm_cy + wn_half,
        wn_n,
        wn_n,
    )
    wn_grid = np.full((wn_n, wn_n), -9999.0, dtype=np.float32)
    reproject(
        source=src_mosaic,
        destination=wn_grid,
        src_transform=src_transform,
        src_crs=src_crs,
        src_nodata=np.nan,
        dst_transform=wn_transform,
        dst_crs=wn_crs,
        dst_nodata=-9999.0,
        resampling=resampling,
    )
    wn_path.parent.mkdir(parents=True, exist_ok=True)
    with rasterio.open(
        wn_path,
        "w",
        driver="GTiff",
        height=wn_n,
        width=wn_n,
        count=1,
        dtype="float32",
        crs=wn_crs,
        transform=wn_transform,
        nodata=-9999.0,
    ) as dst_ds:
        dst_ds.write(wn_grid, 1)

    # Round-trip accuracy verification (E2 done-when check)
    terrain = TerrainProvider.from_site_dir(site_dir, verify_checksums=True)
    check_coords = np.linspace(-half_extent_m * 0.8, half_extent_m * 0.8, 5)
    from_l93 = pyproj.Transformer.from_crs(2154, src_crs.to_epsg(), always_xy=True)
    max_horiz_err = 0.0
    vert_diffs: list[float] = []
    for cy in check_coords:
        for cx in check_coords:
            e, n, _ = site_frame.local_to_lambert93(float(cx), float(cy), 0.0)
            cx2, cy2, _ = site_frame.lambert93_to_local(e, n, 0.0)
            max_horiz_err = max(max_horiz_err, math.hypot(cx2 - float(cx), cy2 - float(cy)))

            z_src = _bilinear_sample_grid(src_mosaic, src_transform, *from_l93.transform(e, n))
            z_tile = terrain.sample(float(cx), float(cy)).height_m
            vert_diffs.append(z_tile - z_src)

    v_arr = np.asarray(vert_diffs, dtype=np.float64)
    return ResampleReport(
        site_dir=site_dir,
        windninja_dem_path=wn_path,
        num_tiles=len(tile_entries),
        cell_size_m=cell_size_m,
        height_scale_m=height_scale_m,
        min_elevation_m=min_elev,
        max_elevation_m=max_elev,
        max_horizontal_roundtrip_m=max_horiz_err,
        max_vertical_diff_m=float(np.max(np.abs(v_arr))),
        rmse_vertical_diff_m=float(np.sqrt(np.mean(v_arr * v_arr))),
        windninja_shape=(wn_n, wn_n),
        windninja_crs=f"EPSG:{wn_epsg}",
    )


def resample_romaniere_from_ign(
    data_dir: Path | None = None,
    sources_manifest_path: Path = DEFAULT_SOURCES_MANIFEST,
    site_dir: Path = DEFAULT_REAL_SITE_DIR,
    windninja_dem_path: Path | None = None,
) -> ResampleReport:
    """Load verified IGN RGE ALTI 1 m tiles and resample into `sites/romaniere-barres-rouges/`."""
    src_dir = data_dir or default_data_dir()
    sources = json.loads(sources_manifest_path.read_text(encoding="utf-8"))
    tile_paths = [src_dir / entry["name"] for entry in sources["files"]]
    for p in tile_paths:
        if not p.exists():
            raise FileNotFoundError(
                f"Missing IGN tile {p}. Run `uv run python -m tools.site_pipeline.acquire_ign` first."
            )

    mosaic, transform = assemble_epsg2154_mosaic(tile_paths)
    return resample_from_mosaic(
        mosaic,
        transform,
        site_dir=site_dir,
        windninja_dem_path=windninja_dem_path,
        sources_metadata=sources,
    )


def canopy_height_path(site_dir: Path) -> Path:
    return site_dir / "landcover" / "canopy_height.tif"


def export_canopy_height(
    mnh_tiles: list[Path],
    site_dir: Path,
    *,
    half_extent_m: float = HALF_EXTENT_M,
    cell_size_m: float = 1.0,
    frame: SiteFrame | None = None,
) -> Path:
    """Write the highest object above ground in each site cell (north-to-south, float32 metres)."""
    mosaic, transform = assemble_epsg2154_mosaic(mnh_tiles)
    n = int(round(2.0 * half_extent_m / cell_size_m))
    crs = CRS.from_proj4((frame or load_site().frame).proj4)
    dst_transform = from_origin(-half_extent_m, half_extent_m, cell_size_m, cell_size_m)
    grid = np.zeros((n, n), dtype=np.float32)
    reproject(
        source=mosaic,
        destination=grid,
        src_transform=transform,
        src_crs=CRS.from_epsg(2154),
        src_nodata=np.nan,
        dst_transform=dst_transform,
        dst_crs=crs,
        dst_nodata=0.0,
        resampling=Resampling.max,
    )
    out = canopy_height_path(site_dir)
    out.parent.mkdir(parents=True, exist_ok=True)
    with rasterio.open(
        out,
        "w",
        driver="GTiff",
        height=n,
        width=n,
        count=1,
        dtype="float32",
        crs=crs,
        transform=dst_transform,
        compress="deflate",
    ) as ds:
        ds.write(np.maximum(grid, 0.0), 1)
    return out


def resample_romaniere_from_lidar(
    data_dir: Path | None = None,
    sources_manifest_path: Path = DEFAULT_LIDAR_MANIFEST,
    site_dir: Path = DEFAULT_REAL_SITE_DIR,
    windninja_dem_path: Path | None = None,
    site: SiteDefinition | None = None,
) -> ResampleReport:
    """Build the site terrain and canopy height from checksummed LiDAR HD tiles."""
    site = site or load_site()
    src_dir = data_dir or default_lidar_dir()
    sources = json.loads(sources_manifest_path.read_text(encoding="utf-8"))
    tiles: dict[str, list[Path]] = {"mnt": [], "mnh": []}
    for entry in sources["files"]:
        path = src_dir / entry["name"]
        if sha256_file(path) != entry["sha256"]:
            raise ValueError(f"SHA-256 mismatch for {path}")
        tiles[entry["product"]].append(path)

    mosaic, transform = assemble_epsg2154_mosaic(tiles["mnt"])
    ground_only = sources | {"files": [f for f in sources["files"] if f["product"] == "mnt"]}
    report = resample_from_mosaic(
        mosaic,
        transform,
        site_dir=site_dir,
        windninja_dem_path=windninja_dem_path,
        sources_metadata=ground_only,
        site=site,
    )
    export_canopy_height(tiles["mnh"], site_dir, frame=site.frame)
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Resample IGN elevation to site frame (P0-E2)")
    parser.add_argument(
        "--source",
        choices=("auto", "lidar", "rge"),
        default="auto",
        help="auto uses LiDAR HD when its tiles are present in %%WINDSIM_DATA%%",
    )
    parser.add_argument("--data-dir", type=Path, default=None)
    parser.add_argument("--site-dir", type=Path, default=DEFAULT_REAL_SITE_DIR)
    parser.add_argument("--windninja-dem", type=Path, default=None)
    args = parser.parse_args(argv)

    use_lidar = args.source == "lidar" or (
        args.source == "auto" and any((args.data_dir or default_lidar_dir()).glob("lidarhd_*.tif"))
    )
    print(f"Elevation source: {'LiDAR HD 0.5 m' if use_lidar else 'RGE ALTI'}")
    build = resample_romaniere_from_lidar if use_lidar else resample_romaniere_from_ign
    if not use_lidar:
        # A canopy from another source would no longer match the ground.
        canopy_height_path(args.site_dir).unlink(missing_ok=True)
    rep = build(
        data_dir=args.data_dir,
        site_dir=args.site_dir,
        windninja_dem_path=args.windninja_dem,
    )
    print(
        f"Resampled site written to: {rep.site_dir} ({rep.num_tiles} tiles @ {rep.cell_size_m} m)"
    )
    print(f"Elevation range: {rep.min_elevation_m:.2f} .. {rep.max_elevation_m:.2f} m NGF-IGN69")
    print(
        f"Horizontal round-trip max error: {rep.max_horizontal_roundtrip_m:.6f} m (limit < 0.1 m)"
    )
    print(
        f"Vertical diff vs source samples: max={rep.max_vertical_diff_m:.4f} m, "
        f"RMSE={rep.rmse_vertical_diff_m:.4f} m (16-bit step = {rep.height_scale_m} m)"
    )
    print(
        f"WindNinja DEM written to: {rep.windninja_dem_path} "
        f"({rep.windninja_shape[0]}x{rep.windninja_shape[1]}, {rep.windninja_crs})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
