"""Download and verify the coarser IGN data around a site that has a `far` area (ADR-0022).

Beyond the 5.2 km detailed square, a cross-country site needs the country it flies over:
- `mnt` and `mnh`: LiDAR HD ground and canopy height at 2 m over the far square
- `photo`: BD ORTHO at 1 m over the far square
- `horizon`: RGE ALTI at 50 m and a photo at 25 m out to the skyline
- `forest`, `buildings` and `lake`: BD Foret V2 stands, BD TOPO footprints and lake outline (GeoJSON)

Files live in %WINDSIM_DATA%\\ign_far\\<site id>\\. Their checksums are committed in
tools/site_pipeline/<site id>_far_sources.json. Licence Ouverte v2.0 (docs/dependencies.md §5).

Usage:
    uv run python -m tools.site_pipeline.acquire_far --site <id> [--verify-only]
"""

from __future__ import annotations

import argparse
import concurrent.futures
import datetime as dt
import json
import math
import os
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import requests

from tools.site_pipeline.acquire_ign import IGN_CRS, IGN_WMS_URL
from tools.site_pipeline.acquire_lidar import LIDAR_PRODUCTS
from tools.site_pipeline.acquire_ortho import IGN_ORTHO_LAYER
from tools.site_pipeline.site_def import SiteDefinition, load_site
from tools.site_pipeline.terrain import sha256_file

IGN_WFS_URL = "https://data.geopf.fr/wfs/ows"
RGE_LAYER = "ELEVATION.ELEVATIONGRIDCOVERAGE"
FOREST_TYPE = "LANDCOVER.FORESTINVENTORY.V2:formation_vegetale"
WATER_TYPE = "BDTOPO_V3:plan_d_eau"
BUILDING_TYPE = "BDTOPO_V3:batiment"
# Single features that a site names by their BD TOPO id
LANDMARK_TYPES = {
    "lake_arm": "BDTOPO_V3:surface_hydrographique",
    "bridge": "BDTOPO_V3:construction_lineaire",
    "campsite": "BDTOPO_V3:zone_d_activite_ou_d_interet",
}
FAR_ELEVATION_CELL_M = 2.0
FAR_PHOTO_CELL_M = 1.0
HORIZON_CELL_M = 50.0
HORIZON_PHOTO_CELL_M = 25.0
# Distances from the launch to the west, south, east and north. Mont Blanc is 50 km east of Annecy.
HORIZON_M = (40000.0, 40000.0, 60000.0, 40000.0)
LICENCE = "Licence Ouverte v2.0 (Etalab) — IGN LiDAR HD, BD ORTHO, RGE ALTI, BD Foret V2, BD TOPO"
_MARGIN_M = 200.0
_TILE_PX = 4000
_WFS_PAGE = 5000  # The most the service returns at once
_ATTEMPTS = 5


@dataclass(frozen=True)
class FarTile:
    product: str
    name: str
    layer: str
    fmt: str
    bbox: tuple[int, int, int, int]
    size_px: tuple[int, int]


def far_data_dir(site: SiteDefinition) -> Path:
    return Path(os.environ.get("WINDSIM_DATA", r"D:\windsim\data")) / "ign_far" / site.id


def _l93_box(site: SiteDefinition, bounds: tuple[float, float, float, float]) -> tuple[float, ...]:
    x0, x1, y0, y1 = bounds
    # The frames are turned by about 2 degrees, so the edges matter as well as the corners.
    pts = [site.frame.local_to_lambert93(x, y) for x in (x0, 0, x1) for y in (y0, 0, y1)]
    return (
        min(p[0] for p in pts) - _MARGIN_M,
        min(p[1] for p in pts) - _MARGIN_M,
        max(p[0] for p in pts) + _MARGIN_M,
        max(p[1] for p in pts) + _MARGIN_M,
    )


def _grid(
    site: SiteDefinition, product: str, layer: str, fmt: str, bounds, cell_m: float, snap_m: int
) -> list[FarTile]:
    e0, n0, e1, n1 = _l93_box(site, bounds)
    size = round(_TILE_PX * cell_m)
    e0, n0 = math.floor(e0 / snap_m) * snap_m, math.floor(n0 / snap_m) * snap_m
    suffix = "tif" if "tiff" in fmt else "jpg"
    tiles = []
    for ty in range(math.ceil((n1 - n0) / size)):
        for tx in range(math.ceil((e1 - e0) / size)):
            e, n = e0 + tx * size, n0 + ty * size
            name = f"{product}_{cell_m:g}m_l93_{e}_{n}.{suffix}"
            box = (e, n, e + size, n + size)
            tiles.append(FarTile(product, name, layer, fmt, box, (_TILE_PX, _TILE_PX)))
    return tiles


def far_tiles(site: SiteDefinition) -> list[FarTile]:
    if site.far is None:
        raise ValueError(f"{site.id} has no far area")
    b = site.far.bounds
    west, south, east, north = HORIZON_M
    around = (-west, east, -south, north)
    tif, jpg = "image/geotiff", "image/jpeg"
    return [
        *_grid(site, "mnt", LIDAR_PRODUCTS["mnt"], tif, b, FAR_ELEVATION_CELL_M, 1000),
        *_grid(site, "mnh", LIDAR_PRODUCTS["mnh"], tif, b, FAR_ELEVATION_CELL_M, 1000),
        *_grid(site, "photo", IGN_ORTHO_LAYER, jpg, b, FAR_PHOTO_CELL_M, 1000),
        *_grid(site, "horizon", RGE_LAYER, tif, around, HORIZON_CELL_M, 10000),
        *_grid(site, "horizon_photo", IGN_ORTHO_LAYER, jpg, around, HORIZON_PHOTO_CELL_M, 10000),
    ]


def _get(url: str, params: dict[str, Any], expect: str) -> requests.Response:
    for attempt in range(1, _ATTEMPTS + 1):
        try:
            resp = requests.get(url, params=params, timeout=300)
            if resp.status_code < 500 and resp.status_code != 429:
                resp.raise_for_status()
                kind = resp.headers.get("Content-Type", "").lower()
                if expect not in kind:
                    raise ValueError(f"Unexpected Content-Type {kind!r}: {resp.text[:200]}")
                return resp
            error = f"HTTP {resp.status_code}"
        except (requests.ConnectionError, requests.Timeout) as exc:
            error = str(exc)
        time.sleep(4.0 * attempt)
    raise RuntimeError(f"{url} failed after {_ATTEMPTS} attempts: {error}")


def _save(path: Path, content: bytes) -> None:
    part = path.with_name(path.name + ".part")
    part.write_bytes(content)
    part.replace(path)


def _download_tile(tile: FarTile, path: Path) -> None:
    params = {
        "SERVICE": "WMS",
        "VERSION": "1.3.0",
        "REQUEST": "GetMap",
        "LAYERS": tile.layer,
        "STYLES": "",
        "CRS": IGN_CRS,
        "BBOX": ",".join(str(v) for v in tile.bbox),
        "WIDTH": tile.size_px[0],
        "HEIGHT": tile.size_px[1],
        "FORMAT": tile.fmt,
    }
    _save(path, _get(IGN_WMS_URL, params, "tiff" if "tiff" in tile.fmt else "jpeg").content)


def _wfs_params(kind: str, box: tuple[float, ...] | None, cql: str | None) -> dict[str, Any]:
    params: dict[str, Any] = {
        "SERVICE": "WFS",
        "VERSION": "2.0.0",
        "REQUEST": "GetFeature",
        "TYPENAMES": kind,
        "SRSNAME": IGN_CRS,
        "OUTPUTFORMAT": "application/json",
        "SORTBY": "id" if kind == FOREST_TYPE else "cleabs",
        "COUNT": _WFS_PAGE,
    }
    if cql:
        params["CQL_FILTER"] = cql
    elif box:
        params["BBOX"] = ",".join(f"{v:.0f}" for v in box) + f",{IGN_CRS}"
    if kind == BUILDING_TYPE:
        params["PROPERTYNAME"] = "cleabs,hauteur,geometrie"
    return params


def _download_features(path: Path, kind: str, box=None, cql: str | None = None) -> None:
    features: dict[str, Any] = {}
    start = 0
    while True:
        params = _wfs_params(kind, box, cql) | {"STARTINDEX": start}
        page = _get(IGN_WFS_URL, params, "json").json()["features"]
        features |= {f["id"]: f for f in page}
        start += len(page)
        if len(page) < _WFS_PAGE:
            break
    ordered = [features[k] for k in sorted(features)]
    if not ordered:
        raise RuntimeError(f"No {kind} feature found")
    text = json.dumps({"type": "FeatureCollection", "features": ordered}, ensure_ascii=False)
    _save(path, text.encode("utf-8"))


def acquire_far(site: SiteDefinition, *, verify_only: bool = False) -> dict[str, Any]:
    """Download what is missing and check every file against the committed manifest."""
    target = far_data_dir(site)
    target.mkdir(parents=True, exist_ok=True)
    manifest_path = site.source_manifest("far")
    recorded = (
        json.loads(manifest_path.read_text(encoding="utf-8")) if manifest_path.exists() else {}
    )
    expected = {f["name"]: f["sha256"] for f in recorded.get("files", [])}

    tiles = far_tiles(site)
    jobs = [(t.name, lambda p, t=t: _download_tile(t, p)) for t in tiles]
    box = _l93_box(site, site.far.bounds)
    jobs.append(("forest.geojson", lambda p: _download_features(p, FOREST_TYPE, box=box)))
    jobs.append(("buildings.geojson", lambda p: _download_features(p, BUILDING_TYPE, box=box)))
    if site.far.lake:
        lake = site.far.lake.replace("'", "''")
        jobs.append(
            (
                "lake.geojson",
                lambda p: _download_features(p, WATER_TYPE, cql=f"toponyme='{lake}'"),
            )
        )
    for key, kind in LANDMARK_TYPES.items():
        if cleabs := getattr(site.far, key):
            jobs.append(
                (
                    f"{key}.geojson",
                    lambda p, k=kind, c=cleabs: _download_features(p, k, cql=f"cleabs='{c}'"),
                )
            )
    missing = [(name, job) for name, job in jobs if not (target / name).exists()]
    if missing and verify_only:
        raise FileNotFoundError(f"Missing in {target}: {', '.join(n for n, _ in missing)}")
    with concurrent.futures.ThreadPoolExecutor(max_workers=5) as pool:
        futures = {pool.submit(job, target / name): name for name, job in missing}
        for k, fut in enumerate(concurrent.futures.as_completed(futures), 1):
            fut.result()
            print(f"  [{k}/{len(missing)}] {futures[fut]}", flush=True)

    boxes = {t.name: t for t in tiles}
    entries = []
    for name, _ in jobs:
        path = target / name
        digest = sha256_file(path)
        if name in expected and digest != expected[name]:
            raise ValueError(
                f"SHA-256 mismatch for {path}: expected {expected[name]}, got {digest}"
            )
        entry: dict[str, Any] = {"name": name, "product": Path(name).stem}
        if name in boxes:
            t = boxes[name]
            entry |= {
                "product": t.product,
                "bbox_epsg2154": list(t.bbox),
                "width_px": t.size_px[0],
                "height_px": t.size_px[1],
                "resolution_m": (t.bbox[2] - t.bbox[0]) / t.size_px[0],
            }
        entries.append(entry | {"size_bytes": path.stat().st_size, "sha256": digest})
    if expected and expected == {e["name"]: e["sha256"] for e in entries}:
        return recorded
    manifest = {
        "schema_version": 0,
        "site_id": site.id,
        "dataset": "IGN LiDAR HD 2 m, BD ORTHO 1 m, RGE ALTI 50 m, BD Foret V2, BD TOPO",
        "source_url": [IGN_WMS_URL, IGN_WFS_URL],
        "crs": IGN_CRS,
        "licence": LICENCE,
        "acquired_utc": dt.datetime.now(dt.UTC).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "files": entries,
    }
    if not verify_only:
        manifest_path.write_text(
            json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
        )
    return manifest


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Acquire the far area of a site")
    parser.add_argument("--site", required=True)
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args(argv)
    manifest = acquire_far(load_site(args.site), verify_only=args.verify_only)
    total = sum(f["size_bytes"] for f in manifest["files"]) / 2**20
    print(f"Verified {len(manifest['files'])} files ({total:.0f} MiB)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
