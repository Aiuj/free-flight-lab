"""Download and verify IGN LiDAR HD 0.5 m tiles for La Romaniere.

Two products cover the same 3x3 grid of 2 km tiles as RGE ALTI (EPSG:2154, float32 GeoTIFF):
- `mnt`: ground elevation without vegetation or buildings (NGF-IGN69)
- `mnh`: height of vegetation and buildings above that ground

Files live in %WINDSIM_DATA%\\ign_lidar_hd\\. Their checksums are committed in
tools/site_pipeline/romaniere_lidar_sources.json.

Usage:
    uv run python -m tools.site_pipeline.acquire_lidar [--verify-only]
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import time
from pathlib import Path
from typing import Any

import rasterio
import requests

from tools.site_pipeline.acquire_ign import (
    IGN_CRS,
    IGN_VERTICAL_DATUM,
    IGN_WMS_URL,
    IgnTileSpec,
    default_tile_specs,
)
from tools.site_pipeline.terrain import sha256_file

LIDAR_PRODUCTS = {
    "mnt": "IGNF_LIDAR-HD_MNT_ELEVATION.ELEVATIONGRIDCOVERAGE.LAMB93",
    "mnh": "IGNF_LIDAR-HD_MNH_ELEVATION.ELEVATIONGRIDCOVERAGE.LAMB93",
}
LIDAR_CELL_M = 0.5
LIDAR_NODATA = -9999.0
LIDAR_LICENCE = "Licence Ouverte v2.0 (Etalab) — IGN LiDAR HD"
DEFAULT_LIDAR_MANIFEST = Path(__file__).resolve().parent / "romaniere_lidar_sources.json"
DOWNLOAD_ATTEMPTS = 4


def default_lidar_dir() -> Path:
    return Path(os.environ.get("WINDSIM_DATA", r"D:\windsim\data")) / "ign_lidar_hd"


def lidar_tile_name(product: str, spec: IgnTileSpec) -> str:
    return f"lidarhd_{product}_50cm_l93_{spec.e_min}_{spec.n_min}.tif"


def _download(layer: str, spec: IgnTileSpec, out_file: Path, timeout_s: float) -> None:
    size = round((spec.e_max - spec.e_min) / LIDAR_CELL_M)
    params = spec.wms_params() | {"LAYERS": layer, "WIDTH": str(size), "HEIGHT": str(size)}
    for attempt in range(1, DOWNLOAD_ATTEMPTS + 1):
        resp = requests.get(IGN_WMS_URL, params=params, timeout=timeout_s)
        if resp.status_code < 500 or attempt == DOWNLOAD_ATTEMPTS:
            break
        time.sleep(5.0 * attempt)  # the service returns occasional 502s under load
    resp.raise_for_status()
    ctype = resp.headers.get("Content-Type", "")
    if "tiff" not in ctype.lower():
        raise RuntimeError(f"Unexpected Content-Type for {out_file.name}: {ctype!r}")
    tmp_file = out_file.with_suffix(".tif.part")
    tmp_file.write_bytes(resp.content)
    tmp_file.replace(out_file)


def acquire_romaniere_lidar(
    data_dir: Path | None = None,
    manifest_path: Path = DEFAULT_LIDAR_MANIFEST,
    *,
    verify_only: bool = False,
    timeout_s: float = 300.0,
    specs: list[IgnTileSpec] | None = None,
    site_id: str = "romaniere-barres-rouges",
) -> dict[str, Any]:
    """Download missing LiDAR HD tiles and check every tile against the committed manifest."""
    target_dir = data_dir or default_lidar_dir()
    target_dir.mkdir(parents=True, exist_ok=True)
    recorded: dict[str, Any] = {}
    if manifest_path.exists():
        recorded = json.loads(manifest_path.read_text(encoding="utf-8"))
    expected = {f["name"]: f["sha256"] for f in recorded.get("files", [])}

    entries: list[dict[str, Any]] = []
    for product, layer in LIDAR_PRODUCTS.items():
        for spec in specs or default_tile_specs():
            name = lidar_tile_name(product, spec)
            path = target_dir / name
            if not path.exists():
                if verify_only:
                    raise FileNotFoundError(f"Missing LiDAR tile (verify_only=True): {path}")
                print(f"Downloading {name}...", flush=True)
                _download(layer, spec, path, timeout_s)
            digest = sha256_file(path)
            if name in expected and digest != expected[name]:
                raise ValueError(
                    f"SHA-256 mismatch for {path}: expected {expected[name]}, got {digest}"
                )
            with rasterio.open(path) as ds:
                size = round((spec.e_max - spec.e_min) / LIDAR_CELL_M)
                if (ds.width, ds.height) != (size, size):
                    raise ValueError(f"{name} is {ds.width}x{ds.height}, expected {size}x{size}")
                values = ds.read(1)
            valid = values[values != LIDAR_NODATA]
            entries.append(
                {
                    "name": name,
                    "product": product,
                    "bbox_epsg2154": [spec.e_min, spec.n_min, spec.e_max, spec.n_max],
                    "size_bytes": path.stat().st_size,
                    "sha256": digest,
                    "range_m": [round(float(valid.min()), 3), round(float(valid.max()), 3)],
                    "nodata_fraction": round(1.0 - valid.size / values.size, 6),
                }
            )

    if expected and expected == {e["name"]: e["sha256"] for e in entries}:
        return recorded  # nothing new: keep the original acquisition date

    manifest: dict[str, Any] = {
        "schema_version": 0,
        "site_id": site_id,
        "dataset": "IGN LiDAR HD 0.5 m (MNT + MNH)",
        "edition": "Geoplateforme WMS-R (live)",
        "layers": LIDAR_PRODUCTS,
        "source_url": IGN_WMS_URL,
        "crs": IGN_CRS,
        "vertical_datum": IGN_VERTICAL_DATUM,
        "cell_size_m": LIDAR_CELL_M,
        "nodata": LIDAR_NODATA,
        "licence": LIDAR_LICENCE,
        "acquired_utc": dt.datetime.now(dt.UTC).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "files": entries,
    }
    if not verify_only:
        manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return manifest


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Acquire/verify IGN LiDAR HD 0.5 m tiles")
    parser.add_argument("--data-dir", type=Path, default=None)
    parser.add_argument("--manifest", type=Path, default=DEFAULT_LIDAR_MANIFEST)
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args(argv)
    manifest = acquire_romaniere_lidar(args.data_dir, args.manifest, verify_only=args.verify_only)
    total_mb = sum(f["size_bytes"] for f in manifest["files"]) / (1024 * 1024)
    print(f"Verified {len(manifest['files'])} LiDAR HD tiles ({total_mb:.0f} MiB)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
