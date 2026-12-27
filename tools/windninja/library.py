"""Build the directional wind library of a site: one WindNinja solve per direction (P3-A1).

Usage:
    uv run python -m tools.windninja.library --site romaniere-barres-rouges

Writes `sites/<id>/wind/*.wsgrid` and `wind/library.json`, which the simulation loads with the wind
type `directional_library`. Solves already in the library are kept unless `--force` is given.
All values are *estimates*: neutral stability, one reference speed, no thermal effects.
"""

from __future__ import annotations

import argparse
import json
import os
import time
from pathlib import Path

import rasterio

from tools.site_pipeline.resample_site import default_windninja_dem_path
from tools.site_pipeline.site_def import DEFAULT_SITE_ID, load_site
from tools.site_pipeline.terrain import TerrainProvider
from tools.windninja.import_vtk import import_windninja_vtk_to_wsgrid
from tools.windninja.runner import WindNinjaConfig, run_windninja
from tools.windninja.wsgrid import WsGrid

DIRECTIONS = 16
REFERENCE_SPEED_MS = 6.0


def direction_label(from_deg: float) -> str:
    """`22.5` -> `22p5deg`, the naming of the P0 solves."""
    return f"{from_deg:g}".replace(".", "p") + "deg"


def write_library_index(wind_dir: Path, site_id: str) -> Path:
    """Index every grid at the reference speed, sorted by direction, one per direction."""
    cases: dict[float, dict[str, object]] = {}
    for sidecar in sorted(wind_dir.glob("*.wsgrid.json")):
        meta = json.loads(sidecar.read_text(encoding="utf-8"))
        if abs(float(meta["speed_ms"]) - REFERENCE_SPEED_MS) > 1e-6:
            continue
        cases[float(meta["from_deg"]) % 360.0] = {
            "from_deg": float(meta["from_deg"]) % 360.0,
            "speed_ms": float(meta["speed_ms"]),
            "wsgrid": f"wind/{sidecar.name.removesuffix('.json')}",
        }
    index = {
        "schema_version": 0,
        "site_id": site_id,
        "status": "estimate",
        "cases": [cases[d] for d in sorted(cases)],
    }
    path = wind_dir / "library.json"
    path.write_text(json.dumps(index, indent=2) + "\n", encoding="utf-8")
    return path


def default_dem(site_id: str) -> Path:
    if site_id == DEFAULT_SITE_ID:
        return default_windninja_dem_path()
    cache = Path(os.environ.get("WINDSIM_CACHE", r"D:\windsim\cache"))
    return cache / "windninja" / f"{site_id}_20m.tif"


def dem_epsg(dem: Path) -> int:
    """UTM zone of the DEM. WindNinja writes its grids in it, and Annecy is one zone further east."""
    with rasterio.open(dem) as src:
        epsg = src.crs.to_epsg() if src.crs else None
    if epsg is None:
        raise ValueError(f"{dem}: no EPSG code")
    return int(epsg)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Directional WindNinja library of a site")
    parser.add_argument("--site", default=DEFAULT_SITE_ID)
    parser.add_argument("--directions", type=int, default=DIRECTIONS)
    parser.add_argument("--threads", type=int, default=8)
    parser.add_argument("--force", action="store_true", help="Solve again even if present")
    args = parser.parse_args(argv)

    site = load_site(args.site)
    wind_dir = site.package_dir / "wind"
    wind_dir.mkdir(parents=True, exist_ok=True)
    terrain = TerrainProvider.from_site_dir(site.package_dir)
    dem = default_dem(site.id)
    epsg = dem_epsg(dem)
    cache = Path(os.environ.get("WINDSIM_CACHE", r"D:\windsim\cache"))
    prefix = "romaniere" if site.id == DEFAULT_SITE_ID else site.id

    for k in range(args.directions):
        from_deg = 360.0 * k / args.directions
        case_id = f"{prefix}-wn4-{direction_label(from_deg)}-6ms"
        target = wind_dir / f"{case_id}.wsgrid"
        if target.exists() and not args.force:
            WsGrid.load(target)  # verifies the checksum
            print(f"{from_deg:6.1f} deg: present")
            continue
        run_dir = cache / "windninja" / "library" / site.id / direction_label(from_deg)
        start = time.perf_counter()
        run_windninja(
            WindNinjaConfig(
                elevation_file=dem,
                output_dir=run_dir,
                input_speed_ms=REFERENCE_SPEED_MS,
                input_direction_from_deg=from_deg,
                num_threads=args.threads,
            )
        )
        vtk = next(p for p in sorted(run_dir.glob("*.vtk")) if not p.name.endswith("_surf.vtk"))
        grid, check = import_windninja_vtk_to_wsgrid(
            vtk,
            terrain,
            case_id=case_id,
            from_deg=from_deg,
            speed_ms=REFERENCE_SPEED_MS,
            src_epsg=epsg,
            half_extent_m=2400.0,
        )
        grid.save(target)
        print(
            f"{from_deg:6.1f} deg: {time.perf_counter() - start:.0f} s, "
            f"w RMSE against the solve {check.rmse_w_ms:.3f} m/s",
            flush=True,
        )
    print(write_library_index(wind_dir, site.id))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
