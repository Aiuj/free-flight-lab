"""Download and verify IGN RGE ALTI 1 m terrain tiles for La Romaniere (P0-E1).

Downloads a 3x3 grid of 2 km x 2 km (2000 x 2000 px, 1 m/px) EPSG:2154 float32 GeoTIFF
tiles covering 6 x 6 km around FFVL Launch 1875 (43.7021, 4.9854) and Landing 1876
(43.6958, 4.9867) from IGN Geoservices WMS-R (Licence Ouverte v2.0).

Downloaded files live in %WINDSIM_DATA%\\ign_rge_alti\\ (default D:\\windsim\\data\\ign_rge_alti\\).
The committed checksum manifest lives at tools/site_pipeline/romaniere_sources.json.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import rasterio
import requests

from tools.site_pipeline.terrain import sha256_file

IGN_WMS_URL = "https://data.geopf.fr/wms-r/wms"
IGN_LAYER = "ELEVATION.ELEVATIONGRIDCOVERAGE.HIGHRES"
IGN_CRS = "EPSG:2154"
IGN_VERTICAL_DATUM = "EPSG:5720 (NGF-IGN69)"
IGN_LICENCE = "Licence Ouverte v2.0 (Etalab) — IGN RGE ALTI 1 m"

DEFAULT_SOURCES_MANIFEST = Path(__file__).resolve().parent / "romaniere_sources.json"

# 6 km x 6 km Lambert-93 bounding box centred near La Romaniere (Launch 1875: E=860057, N=6291242)
GRID_E_MIN = 857000
GRID_N_MIN = 6288000
TILE_SIZE_M = 2000
GRID_TILES_X = 3
GRID_TILES_Y = 3


@dataclass(frozen=True)
class IgnTileSpec:
    """Specification of a single 2 km x 2 km 1 m IGN RGE ALTI GeoTIFF tile."""

    name: str
    tx: int
    ty: int
    e_min: int
    n_min: int
    e_max: int
    n_max: int
    width_px: int = TILE_SIZE_M
    height_px: int = TILE_SIZE_M

    def wms_params(self) -> dict[str, str]:
        return {
            "SERVICE": "WMS",
            "VERSION": "1.3.0",
            "REQUEST": "GetMap",
            "LAYERS": IGN_LAYER,
            "STYLES": "",
            "CRS": IGN_CRS,
            "BBOX": f"{self.e_min},{self.n_min},{self.e_max},{self.n_max}",
            "WIDTH": str(self.width_px),
            "HEIGHT": str(self.height_px),
            "FORMAT": "image/geotiff",
        }


def default_tile_specs() -> list[IgnTileSpec]:
    """Return the 3x3 grid of 2 km x 2 km tiles covering 6 x 6 km around La Romaniere."""
    specs: list[IgnTileSpec] = []
    for ty in range(GRID_TILES_Y):
        for tx in range(GRID_TILES_X):
            e0 = GRID_E_MIN + tx * TILE_SIZE_M
            n0 = GRID_N_MIN + ty * TILE_SIZE_M
            e1 = e0 + TILE_SIZE_M
            n1 = n0 + TILE_SIZE_M
            name = f"rgealti_1m_l93_{e0}_{n0}.tif"
            specs.append(
                IgnTileSpec(name=name, tx=tx, ty=ty, e_min=e0, n_min=n0, e_max=e1, n_max=n1)
            )
    return specs


def default_data_dir() -> Path:
    root = Path(os.environ.get("WINDSIM_DATA", r"D:\windsim\data"))
    return root / "ign_rge_alti"


def _validate_geotiff(path: Path, spec: IgnTileSpec) -> dict[str, float]:
    with rasterio.open(path) as ds:
        if ds.width != spec.width_px or ds.height != spec.height_px:
            raise ValueError(
                f"Tile {path.name} dimensions {ds.width}x{ds.height} != "
                f"expected {spec.width_px}x{spec.height_px}"
            )
        arr = ds.read(1)
        return {
            "min_m": round(float(arr.min()), 3),
            "max_m": round(float(arr.max()), 3),
        }


def acquire_romaniere_ign(
    data_dir: Path | None = None,
    manifest_path: Path = DEFAULT_SOURCES_MANIFEST,
    *,
    verify_only: bool = False,
    force_download: bool = False,
    timeout_s: float = 120.0,
) -> dict[str, Any]:
    """Download missing IGN RGE ALTI 1 m tiles and verify SHA-256 checksums."""
    target_dir = data_dir or default_data_dir()
    target_dir.mkdir(parents=True, exist_ok=True)

    expected_hashes: dict[str, str] = {}
    if manifest_path.exists():
        existing = json.loads(manifest_path.read_text(encoding="utf-8"))
        for entry in existing.get("files", []):
            if "name" in entry and "sha256" in entry:
                expected_hashes[str(entry["name"])] = str(entry["sha256"])

    specs = default_tile_specs()
    file_entries: list[dict[str, Any]] = []

    for spec in specs:
        out_file = target_dir / spec.name
        needs_download = force_download or not out_file.exists()

        if needs_download:
            if verify_only:
                raise FileNotFoundError(f"Missing IGN tile (verify_only=True): {out_file}")
            print(
                f"Downloading {spec.name} ({spec.e_min}..{spec.e_max}, {spec.n_min}..{spec.n_max})..."
            )
            resp = requests.get(IGN_WMS_URL, params=spec.wms_params(), timeout=timeout_s)
            resp.raise_for_status()
            ctype = resp.headers.get("Content-Type", "")
            if "tiff" not in ctype.lower() and "octet-stream" not in ctype.lower():
                raise RuntimeError(
                    f"Unexpected Content-Type for {spec.name}: {ctype!r} "
                    f"(body starts with {resp.text[:200]!r})"
                )
            tmp_file = out_file.with_suffix(".tif.part")
            tmp_file.write_bytes(resp.content)
            tmp_file.replace(out_file)

        stats = _validate_geotiff(out_file, spec)
        digest = sha256_file(out_file)
        if spec.name in expected_hashes and not force_download:
            if digest != expected_hashes[spec.name]:
                raise ValueError(
                    f"SHA-256 mismatch for {out_file}: "
                    f"expected {expected_hashes[spec.name]}, got {digest}"
                )

        file_entries.append(
            {
                "name": spec.name,
                "tx": spec.tx,
                "ty": spec.ty,
                "bbox_epsg2154": [spec.e_min, spec.n_min, spec.e_max, spec.n_max],
                "width_px": spec.width_px,
                "height_px": spec.height_px,
                "size_bytes": out_file.stat().st_size,
                "sha256": digest,
                "elevation_range_m": stats,
            }
        )

    manifest: dict[str, Any] = {
        "schema_version": 0,
        "site_id": "romaniere-barres-rouges",
        "dataset": "IGN RGE ALTI 1 m (MNT)",
        "edition": "Geoservices WMS-R HIGHRES (live)",
        "layer": IGN_LAYER,
        "source_url": IGN_WMS_URL,
        "crs": IGN_CRS,
        "vertical_datum": IGN_VERTICAL_DATUM,
        "licence": IGN_LICENCE,
        "acquired_utc": dt.datetime.now(dt.UTC).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "rasterio_version": rasterio.__version__,
        "gdal_version": rasterio.__gdal_version__,
        "files": file_entries,
    }

    if not verify_only:
        manifest_path.parent.mkdir(parents=True, exist_ok=True)
        manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    return manifest


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Acquire/verify IGN RGE ALTI 1 m tiles (P0-E1)")
    parser.add_argument(
        "--data-dir", type=Path, default=None, help="Override WINDSIM_DATA\\ign_rge_alti"
    )
    parser.add_argument(
        "--manifest",
        type=Path,
        default=DEFAULT_SOURCES_MANIFEST,
        help="Path to sources manifest JSON",
    )
    parser.add_argument("--verify-only", action="store_true", help="Verify existing files only")
    parser.add_argument("--force", action="store_true", help="Re-download all tiles")
    args = parser.parse_args(argv)

    manifest = acquire_romaniere_ign(
        data_dir=args.data_dir,
        manifest_path=args.manifest,
        verify_only=args.verify_only,
        force_download=args.force,
    )
    total_mb = sum(f["size_bytes"] for f in manifest["files"]) / (1024 * 1024)
    print(
        f"Verified {len(manifest['files'])} IGN RGE ALTI 1 m tiles ({total_mb:.1f} MiB) "
        f"-> manifest: {args.manifest}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
