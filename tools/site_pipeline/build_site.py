"""Build a playable site at the reference level of detail from its definition file.

Usage (docs/setup/adding-a-site.md):
    uv run python -m tools.site_pipeline.build_site --site <id> [--verify-only]

Steps: IGN LiDAR HD 0.5 m and BD ORTHO 20 cm (download or verify), terrain, Unreal heightmap and
photo tiles, measured vegetation, detail check. Then: scripts/unreal.ps1 generate-site -Site <id>.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path

from tools.site_pipeline.acquire_far import acquire_far
from tools.site_pipeline.acquire_lidar import acquire_romaniere_lidar as acquire_lidar
from tools.site_pipeline.acquire_ortho import acquire_romaniere_ortho as acquire_ortho
from tools.site_pipeline.far import build_far
from tools.site_pipeline.resample_site import resample_romaniere_from_lidar as resample_lidar
from tools.site_pipeline.site_def import lidar_tile_specs, load_site, ortho_tile_specs
from tools.site_pipeline.site_quality import check_site, print_report
from tools.site_pipeline.ue_terrain import export_ue_terrain_and_ortho
from tools.site_pipeline.vegetation import generate_site_vegetation

MAX_NODATA_FRACTION = 0.01
BUILD_DIR = Path(__file__).resolve().parents[2] / "build" / "site"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build one site at full detail")
    parser.add_argument("--site", required=True, help="Site id, or a definition .json path")
    parser.add_argument("--site-dir", type=Path, default=None, help="Default sites/<id>")
    parser.add_argument("--verify-only", action="store_true", help="Never download")
    args = parser.parse_args(argv)

    site = load_site(args.site)
    site_dir = args.site_dir or site.package_dir

    print(f"=== 1/5 IGN LiDAR HD and BD ORTHO for {site.id} ===")
    lidar = acquire_lidar(
        manifest_path=site.source_manifest("lidar"),
        verify_only=args.verify_only,
        specs=lidar_tile_specs(site),
        site_id=site.id,
    )
    holes = [f["name"] for f in lidar["files"] if f["nodata_fraction"] > MAX_NODATA_FRACTION]
    if holes:
        raise SystemExit(
            "LiDAR HD does not fully cover this site, so it cannot reach the reference detail. "
            f"Tiles with gaps: {', '.join(holes)}"
        )
    acquire_ortho(
        manifest_path=site.source_manifest("ortho"),
        verify_only=args.verify_only,
        specs=ortho_tile_specs(site),
        site_id=site.id,
    )

    print("=== 2/5 Terrain and canopy height ===")
    # An existing DEM may be the input of computed wind fields (ADR-0014), so it is kept.
    cache = Path(os.environ.get("WINDSIM_CACHE", r"D:\windsim\cache"))
    wn_dem = cache / "windninja" / f"{site.id}_20m.tif"
    if wn_dem.exists():
        wn_dem = BUILD_DIR / site.id / "windninja_20m.tif"
    terrain = resample_lidar(
        sources_manifest_path=site.source_manifest("lidar"),
        site_dir=site_dir,
        windninja_dem_path=wn_dem,
        site=site,
    )
    print(f"  {terrain.min_elevation_m:.0f} to {terrain.max_elevation_m:.0f} m, DEM {wn_dem}")

    print("=== 3/5 Unreal heightmap and photo tiles ===")
    export_ue_terrain_and_ortho(
        site_dir=site_dir, ortho_sources_manifest=site.source_manifest("ortho")
    )

    print("=== 4/5 Vegetation ===")
    plants = generate_site_vegetation(
        site_dir=site_dir,
        plot_png_path=BUILD_DIR / site.id / "vegetation.png",
        max_plant_height_m=site.max_plant_height_m,
        vegetation=site.vegetation,
    )
    print(f"  {plants.total_instances:,} instances")

    if site.far is not None:
        print("=== Far area: ground, photo, lake, horizon and forests ===")
        acquire_far(site, verify_only=args.verify_only)
        far = build_far(site, site_dir)
        print(f"  {far['forest']['plants']:,} plants in the whole area")

    print("=== 5/5 Detail check ===")
    report = check_site(site_dir)
    print_report(report)
    return 0 if report.passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
