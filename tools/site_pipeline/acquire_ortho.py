"""Download and verify IGN BD ORTHO 20 cm RGB aerial tiles for La Romaniere (P1).

Downloads a 7x7 grid of 800 m x 800 m (4000 x 4000 px, 0.20 m/px) EPSG:2154 RGB JPEG
tiles covering 5.6 km x 5.6 km around FFVL Launch 1875 (43.7021, 4.9854) and Landing 1876
(43.6958, 4.9867) from IGN Geoplateforme WMS-R (Licence Ouverte v2.0, approved in
docs/dependencies.md §6.1).

Downloaded files live in %WINDSIM_DATA%\\ign_bd_ortho\\ (default D:\\windsim\\data\\ign_bd_ortho\\).
The committed checksum manifest lives at tools/site_pipeline/romaniere_ortho_sources.json.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import datetime as dt
import json
import os
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import requests
from PIL import Image

from tools.site_pipeline.terrain import sha256_file

IGN_WMS_URL = "https://data.geopf.fr/wms-r/wms"
IGN_ORTHO_LAYER = "ORTHOIMAGERY.ORTHOPHOTOS"
IGN_CRS = "EPSG:2154"
IGN_ORTHO_LICENCE = "Licence Ouverte v2.0 (Etalab) — IGN BD ORTHO 20 cm"
IGN_ORTHO_ATTRIBUTION = "IGN — BD ORTHO® (20 cm, Licence Ouverte v2.0)"

DEFAULT_ORTHO_SOURCES_MANIFEST = Path(__file__).resolve().parent / "romaniere_ortho_sources.json"

# 5.6 km x 5.6 km Lambert-93 bounding box covering the 5.2 x 5.2 km local site
# (L93 site corners span E: 857392..862722, N: 6288577..6293907) with >= 90 m margin.
ORTHO_GRID_E_MIN = 857200
ORTHO_GRID_N_MIN = 6288400
ORTHO_TILE_SIZE_M = 800
ORTHO_RESOLUTION_M = 0.20
ORTHO_TILE_PX = int(round(ORTHO_TILE_SIZE_M / ORTHO_RESOLUTION_M))  # 4000 px
ORTHO_GRID_TILES_X = 7
ORTHO_GRID_TILES_Y = 7


@dataclass(frozen=True)
class OrthoTileSpec:
    """Specification of a single 800 m x 800 m 20 cm IGN BD ORTHO RGB tile."""

    name: str
    tx: int
    ty: int
    e_min: int
    n_min: int
    e_max: int
    n_max: int
    width_px: int = ORTHO_TILE_PX
    height_px: int = ORTHO_TILE_PX

    def wms_params(self) -> dict[str, str]:
        return {
            "SERVICE": "WMS",
            "VERSION": "1.3.0",
            "REQUEST": "GetMap",
            "LAYERS": IGN_ORTHO_LAYER,
            "STYLES": "",
            "CRS": IGN_CRS,
            "BBOX": f"{self.e_min},{self.n_min},{self.e_max},{self.n_max}",
            "WIDTH": str(self.width_px),
            "HEIGHT": str(self.height_px),
            "FORMAT": "image/jpeg",
        }


def default_ortho_tile_specs() -> list[OrthoTileSpec]:
    """Return the 7x7 grid of 800 m x 800 m 20 cm tiles covering 5.6 x 5.6 km."""
    specs: list[OrthoTileSpec] = []
    for ty in range(ORTHO_GRID_TILES_Y):
        for tx in range(ORTHO_GRID_TILES_X):
            e0 = ORTHO_GRID_E_MIN + tx * ORTHO_TILE_SIZE_M
            n0 = ORTHO_GRID_N_MIN + ty * ORTHO_TILE_SIZE_M
            e1 = e0 + ORTHO_TILE_SIZE_M
            n1 = n0 + ORTHO_TILE_SIZE_M
            name = f"bdortho_20cm_l93_{e0}_{n0}.jpg"
            specs.append(
                OrthoTileSpec(name=name, tx=tx, ty=ty, e_min=e0, n_min=n0, e_max=e1, n_max=n1)
            )
    return specs


def default_ortho_data_dir() -> Path:
    root = Path(os.environ.get("WINDSIM_DATA", r"D:\windsim\data"))
    return root / "ign_bd_ortho"


def _validate_jpeg(path: Path, spec: OrthoTileSpec) -> None:
    with Image.open(path) as img:
        if img.size != (spec.width_px, spec.height_px):
            raise ValueError(
                f"Ortho tile {path.name} dimensions {img.size} != "
                f"expected ({spec.width_px}, {spec.height_px})"
            )
        if img.mode != "RGB":
            raise ValueError(f"Ortho tile {path.name} mode {img.mode!r} != 'RGB'")


def _download_single_tile(
    spec: OrthoTileSpec,
    out_file: Path,
    *,
    timeout_s: float = 120.0,
    max_retries: int = 3,
) -> None:
    last_err: Exception | None = None
    for attempt in range(1, max_retries + 1):
        try:
            resp = requests.get(IGN_WMS_URL, params=spec.wms_params(), timeout=timeout_s)
            resp.raise_for_status()
            ctype = resp.headers.get("Content-Type", "")
            if "jpeg" not in ctype.lower() and "jpg" not in ctype.lower():
                raise RuntimeError(
                    f"Unexpected Content-Type for {spec.name}: {ctype!r} "
                    f"(body starts with {resp.text[:200]!r})"
                )
            tmp_file = out_file.with_suffix(".jpg.part")
            tmp_file.write_bytes(resp.content)
            _validate_jpeg(tmp_file, spec)
            tmp_file.replace(out_file)
            return
        except Exception as exc:  # noqa: BLE001
            last_err = exc
            if attempt < max_retries:
                time.sleep(1.5 * attempt)
    raise RuntimeError(
        f"Failed to download {spec.name} after {max_retries} attempts: {last_err}"
    ) from last_err


def acquire_romaniere_ortho(
    data_dir: Path | None = None,
    manifest_path: Path = DEFAULT_ORTHO_SOURCES_MANIFEST,
    *,
    verify_only: bool = False,
    force_download: bool = False,
    timeout_s: float = 120.0,
    max_workers: int = 6,
    specs: list[OrthoTileSpec] | None = None,
    site_id: str = "romaniere-barres-rouges",
) -> dict[str, Any]:
    """Download missing IGN BD ORTHO 20 cm tiles and verify SHA-256 checksums."""
    target_dir = data_dir or default_ortho_data_dir()
    target_dir.mkdir(parents=True, exist_ok=True)

    expected_hashes: dict[str, str] = {}
    if manifest_path.exists():
        existing = json.loads(manifest_path.read_text(encoding="utf-8"))
        for entry in existing.get("files", []):
            if "name" in entry and "sha256" in entry:
                expected_hashes[str(entry["name"])] = str(entry["sha256"])

    specs = specs or default_ortho_tile_specs()
    to_download: list[tuple[OrthoTileSpec, Path]] = []

    for spec in specs:
        out_file = target_dir / spec.name
        if force_download or not out_file.exists():
            if verify_only:
                raise FileNotFoundError(f"Missing IGN BD ORTHO tile (verify_only=True): {out_file}")
            to_download.append((spec, out_file))

    if to_download:
        print(
            f"Downloading {len(to_download)}/{len(specs)} IGN BD ORTHO 20 cm tiles "
            f"into {target_dir} (workers={max_workers})..."
        )
        t0 = time.perf_counter()
        completed = 0
        with concurrent.futures.ThreadPoolExecutor(max_workers=max_workers) as pool:
            futs = {
                pool.submit(_download_single_tile, spec, out_file, timeout_s=timeout_s): spec
                for spec, out_file in to_download
            }
            for fut in concurrent.futures.as_completed(futs):
                spec = futs[fut]
                fut.result()
                completed += 1
                if completed % 7 == 0 or completed == len(to_download):
                    elapsed = time.perf_counter() - t0
                    print(f"  [{completed}/{len(to_download)}] {spec.name} ({elapsed:.1f}s)")

    file_entries: list[dict[str, Any]] = []
    for spec in specs:
        out_file = target_dir / spec.name
        _validate_jpeg(out_file, spec)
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
                "resolution_m": ORTHO_RESOLUTION_M,
                "size_bytes": out_file.stat().st_size,
                "sha256": digest,
            }
        )

    manifest: dict[str, Any] = {
        "schema_version": 0,
        "site_id": site_id,
        "dataset": "IGN BD ORTHO 20 cm (RGB)",
        "edition": "Geoplateforme WMS-R ORTHOPHOTOS (live)",
        "layer": IGN_ORTHO_LAYER,
        "source_url": IGN_WMS_URL,
        "crs": IGN_CRS,
        "resolution_m": ORTHO_RESOLUTION_M,
        "format": "image/jpeg",
        "licence": IGN_ORTHO_LICENCE,
        "attribution": IGN_ORTHO_ATTRIBUTION,
        "acquired_utc": dt.datetime.now(dt.UTC).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "files": file_entries,
    }

    if not verify_only:
        manifest_path.parent.mkdir(parents=True, exist_ok=True)
        manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    return manifest


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Acquire/verify IGN BD ORTHO 20 cm tiles (P1)")
    parser.add_argument(
        "--data-dir", type=Path, default=None, help="Override WINDSIM_DATA\\ign_bd_ortho"
    )
    parser.add_argument(
        "--manifest",
        type=Path,
        default=DEFAULT_ORTHO_SOURCES_MANIFEST,
        help="Path to ortho sources manifest JSON",
    )
    parser.add_argument("--verify-only", action="store_true", help="Verify existing files only")
    parser.add_argument("--force", action="store_true", help="Re-download all tiles")
    parser.add_argument("--workers", type=int, default=6, help="Concurrent download threads")
    args = parser.parse_args(argv)

    manifest = acquire_romaniere_ortho(
        data_dir=args.data_dir,
        manifest_path=args.manifest,
        verify_only=args.verify_only,
        force_download=args.force,
        max_workers=args.workers,
    )
    total_mb = sum(f["size_bytes"] for f in manifest["files"]) / (1024 * 1024)
    print(
        f"Verified {len(manifest['files'])} IGN BD ORTHO 20 cm tiles ({total_mb:.1f} MiB) "
        f"-> manifest: {args.manifest}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
