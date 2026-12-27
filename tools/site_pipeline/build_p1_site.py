"""Single reproducible entrypoint to generate all P1 site terrain, ortho, and vegetation assets.

Usage:
    uv run python -m tools.site_pipeline.build_p1_site
    uv run python -m tools.site_pipeline.build_p1_site --site-dir C:\\Dev\\free-flight-lab\\sites\\romaniere-barres-rouges

Steps:
1. Verify (or download if missing) IGN BD ORTHO 20 cm tiles in %WINDSIM_DATA%\\ign_bd_ortho\\
   with SHA-256 verification against tools/site_pipeline/romaniere_ortho_sources.json.
2. Export UE Landscape 16-bit heightmap (4033x4033), ortho_overview.png (4096x4096),
   8x8 high-res 20 cm ortho_tiles, and ue_terrain_meta.json with verified height parity.
3. Classify Provence landcover from BD ORTHO + RGE ALTI 1 m DEM, export
   landcover_classes.png, vegetation_instances.csv, landcover_meta.json, and
   build/demo/romaniere_ortho_vegetation.png.
"""

from __future__ import annotations

import argparse
from pathlib import Path

from tools.site_pipeline.acquire_ortho import (
    DEFAULT_ORTHO_SOURCES_MANIFEST,
    acquire_romaniere_ortho,
)
from tools.site_pipeline.resample_site import DEFAULT_REAL_SITE_DIR
from tools.site_pipeline.ue_terrain import export_ue_terrain_and_ortho
from tools.site_pipeline.vegetation import DEFAULT_VEG_RNG_SEED, generate_site_vegetation


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build all P1 La Romaniere terrain, BD ORTHO, and vegetation assets"
    )
    parser.add_argument("--site-dir", type=Path, default=DEFAULT_REAL_SITE_DIR)
    parser.add_argument("--ortho-data-dir", type=Path, default=None)
    parser.add_argument("--ortho-manifest", type=Path, default=DEFAULT_ORTHO_SOURCES_MANIFEST)
    parser.add_argument("--overview-size", type=int, default=4096)
    parser.add_argument("--ortho-tile-grid", type=int, default=8)
    parser.add_argument("--skip-detail-tiles", action="store_true")
    parser.add_argument("--veg-grid-size", type=int, default=2600)
    parser.add_argument("--veg-seed", type=int, default=DEFAULT_VEG_RNG_SEED)
    parser.add_argument("--max-instances", type=int, default=100000)
    parser.add_argument(
        "--plot",
        type=Path,
        default=Path(__file__).resolve().parents[2]
        / "build"
        / "demo"
        / "romaniere_ortho_vegetation.png",
    )
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args(argv)

    print("=== Step 1/3: IGN BD ORTHO 20 cm verification ===")
    acquire_romaniere_ortho(
        data_dir=args.ortho_data_dir,
        manifest_path=args.ortho_manifest,
        verify_only=args.verify_only,
    )

    print("=== Step 2/3: UE Landscape heightmap & BD ORTHO resampling ===")
    ue_rep = export_ue_terrain_and_ortho(
        site_dir=args.site_dir,
        ortho_data_dir=args.ortho_data_dir,
        ortho_sources_manifest=args.ortho_manifest,
        overview_size_px=args.overview_size,
        ortho_tile_grid=args.ortho_tile_grid,
        skip_detail_tiles=args.skip_detail_tiles,
    )
    print(
        f"  Heightmap: {ue_rep.heightmap_path} ({ue_rep.width_px}x{ue_rep.height_px}), "
        f"vertex max err = {ue_rep.parity.vertex_max_abs_err_m * 100:.3f} cm, "
        f"interior RMSE = {ue_rep.parity.interior_rmse_m * 100:.3f} cm"
    )

    print("=== Step 3/3: Aerial-imagery landcover & vegetation instances ===")
    veg_rep = generate_site_vegetation(
        site_dir=args.site_dir,
        grid_size_px=args.veg_grid_size,
        rng_seed=args.veg_seed,
        max_instances=args.max_instances,
        plot_png_path=args.plot,
    )
    print(f"  Vegetation: {veg_rep.total_instances:,} instances -> {veg_rep.instances_csv_path}")
    if veg_rep.plot_png_path is not None:
        print(f"  Verification plot: {veg_rep.plot_png_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
