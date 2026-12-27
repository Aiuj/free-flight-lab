"""Low-resolution relief and photo of the south-east of France for the 3D start map (ADR-0025).

The start page shows every site on one relief map. This tool downloads the same IGN products as the
site horizons, at 200 m (height) and 50 m (photo), for one square in Lambert-93, and writes what
`scripts/unreal.ps1 generate-region` turns into a mesh and a texture:
- `sites/_region/south-france/region_height.r16`: metres * 10 + 1000, row 0 in the north
- `sites/_region/south-france/region_photo.png`: 8192 px
- `sites/_region/south-france/region.json`: bounds and scales

IGN publishes no height beyond the border. There the relief sinks and the photo fades, so that the
map never shows invented ground as real.

Usage:
    uv run python -m tools.site_pipeline.region [--verify-only]
"""

from __future__ import annotations

import argparse
import concurrent.futures
import datetime as dt
import json
import os
from pathlib import Path
from typing import Any

import numpy as np
import rasterio
from PIL import Image

from tools.site_pipeline.acquire_far import RGE_LAYER, FarTile, _download_tile
from tools.site_pipeline.acquire_ign import IGN_CRS, IGN_WMS_URL
from tools.site_pipeline.acquire_ortho import IGN_ORTHO_LAYER
from tools.site_pipeline.terrain import sha256_file

REGION_ID = "south-france"
BOUNDS_L93 = (700_000, 6_190_000, 1_100_000, 6_590_000)
HEIGHT_PX = 2000
PHOTO_TILE_PX = 4000
PHOTO_PX = 8192
MESH_CELLS = 640
HEIGHT_SCALE_M = 0.1
HEIGHT_OFFSET_M = -100.0
FADE_COLOUR = (9, 28, 48)
_NO_DATA_BELOW_M = -50.0
_BORDER_FADE_M = 30_000.0
_FOREIGN_FADE_M = 45_000.0

REPO_ROOT = Path(__file__).resolve().parents[2]
MANIFEST = Path(__file__).with_name("region_sources.json")
OUT_DIR = REPO_ROOT / "sites" / "_region" / REGION_ID


def region_tiles() -> list[FarTile]:
    e0, n0, e1, n1 = BOUNDS_L93
    half = (e1 - e0) // 2
    height = FarTile(
        "height",
        "height_200m.tif",
        RGE_LAYER,
        "image/geotiff",
        BOUNDS_L93,
        (HEIGHT_PX, HEIGHT_PX),
    )
    photos = [
        FarTile(
            "photo",
            f"photo_50m_l93_{e}_{n}.jpg",
            IGN_ORTHO_LAYER,
            "image/jpeg",
            (e, n, e + half, n + half),
            (PHOTO_TILE_PX, PHOTO_TILE_PX),
        )
        for n in (n0, n0 + half)
        for e in (e0, e0 + half)
    ]
    return [height, *photos]


def region_data_dir() -> Path:
    return Path(os.environ.get("WINDSIM_DATA", r"D:\windsim\data")) / "ign_region" / REGION_ID


def acquire(*, verify_only: bool = False) -> list[Path]:
    """Download what is missing and check every file against the committed manifest."""
    target = region_data_dir()
    target.mkdir(parents=True, exist_ok=True)
    tiles = region_tiles()
    recorded = json.loads(MANIFEST.read_text(encoding="utf-8")) if MANIFEST.exists() else {}
    expected = {f["name"]: f["sha256"] for f in recorded.get("files", [])}
    missing = [t for t in tiles if not (target / t.name).exists()]
    if missing and verify_only:
        raise FileNotFoundError(f"Missing in {target}: {', '.join(t.name for t in missing)}")
    with concurrent.futures.ThreadPoolExecutor(max_workers=5) as pool:
        list(pool.map(lambda t: _download_tile(t, target / t.name), missing))
    entries: list[dict[str, Any]] = []
    for t in tiles:
        path = target / t.name
        digest = sha256_file(path)
        if t.name in expected and digest != expected[t.name]:
            raise ValueError(f"SHA-256 mismatch for {path}")
        entries.append(
            {
                "name": t.name,
                "product": t.product,
                "layer": t.layer,
                "bbox_epsg2154": list(t.bbox),
                "width_px": t.size_px[0],
                "height_px": t.size_px[1],
                "size_bytes": path.stat().st_size,
                "sha256": digest,
            }
        )
    if not verify_only and expected != {e["name"]: e["sha256"] for e in entries}:
        manifest = {
            "schema_version": 0,
            "region_id": REGION_ID,
            "source_url": IGN_WMS_URL,
            "crs": IGN_CRS,
            "licence": "Licence Ouverte v2.0 (Etalab) — IGN RGE ALTI, BD ORTHO",
            "acquired_utc": dt.datetime.now(dt.UTC).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "files": entries,
        }
        MANIFEST.write_text(
            json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
        )
    return [target / t.name for t in tiles]


def nearest_known(missing: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Row and column of the nearest known cell, and its distance in cells (jump flooding)."""
    rows, cols = np.indices(missing.shape, dtype=np.int32)
    near_r = np.where(missing, -1, rows).astype(np.int32)
    near_c = np.where(missing, -1, cols).astype(np.int32)
    best = np.where(missing, np.inf, 0.0)
    n_rows, n_cols = missing.shape
    step = 2 ** max(int(np.ceil(np.log2(max(missing.shape)))) - 1, 0)
    while step >= 1:
        for dr in (-step, 0, step):
            for dc in (-step, 0, step):
                if dr == 0 and dc == 0:
                    continue
                to = np.s_[max(0, -dr) : n_rows - max(0, dr), max(0, -dc) : n_cols - max(0, dc)]
                of = np.s_[max(0, dr) : n_rows - max(0, -dr), max(0, dc) : n_cols - max(0, -dc)]
                cand_r, cand_c = near_r[of].copy(), near_c[of].copy()
                dist = np.hypot((cand_r - rows[to]).astype(float), cand_c - cols[to])
                closer = (cand_r >= 0) & (dist < best[to])
                near_r[to] = np.where(closer, cand_r, near_r[to])
                near_c[to] = np.where(closer, cand_c, near_c[to])
                best[to] = np.where(closer, dist, best[to])
        step //= 2
    return near_r, near_c, best


def _resize(values: np.ndarray, n: int) -> np.ndarray:
    image = Image.fromarray(values.astype(np.float32))
    return np.asarray(image.resize((n, n), Image.Resampling.BILINEAR)).astype(np.float64)


def fill_missing_height(height_m: np.ndarray, cell_m: float) -> tuple[np.ndarray, np.ndarray]:
    """Heights without holes, and the distance (m) of each cell to the nearest measured one.

    Beyond the data the ground sinks smoothly to sea level.
    """
    missing = height_m < _NO_DATA_BELOW_M
    if not missing.any():
        return np.maximum(height_m, 0.0), np.zeros_like(height_m)
    near_r, near_c, cells = nearest_known(missing)
    distance = cells * cell_m
    edge = np.maximum(height_m[near_r, near_c], 0.0)
    filled = np.where(missing, edge * np.exp(-distance / 12_000.0), np.maximum(height_m, 0.0))
    # Smooth the streaks that the nearest heights leave, more and more away from the data.
    n = height_m.shape[0]
    smooth = _resize(_resize(filled, max(n // 20, 2)), n)
    share = np.clip(distance / 8_000.0, 0.0, 1.0)
    return filled + share * (smooth - filled), distance


def border_fade(n: int, cell_m: float) -> np.ndarray:
    """1 inside the map, 0 on its edge."""
    along = np.minimum(np.arange(n), np.arange(n)[::-1]) * cell_m
    ramp = np.clip(along / _BORDER_FADE_M, 0.0, 1.0)
    ramp = ramp * ramp * (3.0 - 2.0 * ramp)
    return np.minimum.outer(ramp, ramp)


def build(paths: list[Path], out: Path = OUT_DIR) -> dict[str, Any]:
    e0, n0, e1, n1 = BOUNDS_L93
    span = float(e1 - e0)
    with rasterio.open(paths[0]) as src:
        height = src.read(1).astype(np.float64)
    cell = span / height.shape[0]
    filled, distance = fill_missing_height(height, cell)
    visible = border_fade(height.shape[0], cell)
    mesh = _resize(filled * visible, MESH_CELLS + 1)
    out.mkdir(parents=True, exist_ok=True)
    raw = np.clip((mesh - HEIGHT_OFFSET_M) / HEIGHT_SCALE_M, 0, 65535).round().astype("<u2")
    (out / "region_height.r16").write_bytes(raw.tobytes())

    photo = Image.new("RGB", (2 * PHOTO_TILE_PX, 2 * PHOTO_TILE_PX))
    for tile, path in zip(region_tiles()[1:], paths[1:], strict=True):
        column = (tile.bbox[0] - e0) // (tile.bbox[2] - tile.bbox[0])
        row = 1 - (tile.bbox[1] - n0) // (tile.bbox[3] - tile.bbox[1])
        with Image.open(path) as img:
            photo.paste(img.convert("RGB"), (column * PHOTO_TILE_PX, row * PHOTO_TILE_PX))
    photo = photo.resize((PHOTO_PX, PHOTO_PX), Image.Resampling.LANCZOS)
    # At sea IGN has no height either: only land beyond the border fades.
    rgb = np.asarray(photo.resize(height.shape[::-1], Image.Resampling.BOX)).astype(np.float64)
    blue = (rgb[..., 2] > 1.4 * rgb[..., 0] + 20).astype(np.float64)
    sea = _resize(_resize(blue, blue.shape[0] // 8), blue.shape[0])  # Without single pixels
    foreign = np.exp(-distance / _FOREIGN_FADE_M)
    alpha = visible * np.maximum(foreign, np.clip(sea, 0.0, 1.0))
    mask = Image.fromarray((np.clip(alpha, 0, 1) * 255).astype(np.uint8)).resize(photo.size)
    Image.composite(photo, Image.new("RGB", photo.size, FADE_COLOUR), mask).save(
        out / "region_photo.png"
    )
    meta = {
        "schema_version": 0,
        "region_id": REGION_ID,
        "crs": IGN_CRS,
        "bounds_l93_m": {"e_min": e0, "n_min": n0, "e_max": e1, "n_max": n1},
        "n": MESH_CELLS + 1,
        "height_scale_m": HEIGHT_SCALE_M,
        "height_offset_m": HEIGHT_OFFSET_M,
        "height_file": "region_height.r16",
        "photo_file": "region_photo.png",
        "attribution": "IGN — RGE ALTI, BD ORTHO (Licence Ouverte 2.0)",
    }
    (out / "region.json").write_text(
        json.dumps(meta, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    return meta


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Relief map of the start page")
    parser.add_argument("--verify-only", action="store_true", help="check the downloads and stop")
    args = parser.parse_args(argv)
    paths = acquire(verify_only=args.verify_only)
    print(f"Verified {len(paths)} files in {region_data_dir()}")
    if not args.verify_only:
        build(paths)
        print(f"Wrote {OUT_DIR}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
