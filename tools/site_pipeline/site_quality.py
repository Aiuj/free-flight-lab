"""Reject a built site that is less detailed than the reference level (ADR-0018).

Usage:
    uv run python -m tools.site_pipeline.site_quality --site <id> [--site-dir DIR]
"""

from __future__ import annotations

import argparse
import json
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import rasterio
from PIL import Image

from tools.site_pipeline.site_def import HALF_EXTENT_M, load_site

TERRAIN_CELL_M = 1.0
TERRAIN_SOURCE = "IGN LiDAR HD"
HEIGHTMAP_PX = 4033
ORTHO_TILE_GRID = 8
ORTHO_RESOLUTION_M = 0.2
ORTHO_OVERVIEW_PX = 4096
ELEVATION_WARNING_M = 5.0


@dataclass(frozen=True)
class QualityReport:
    failures: list[str]
    warnings: list[str]

    @property
    def passed(self) -> bool:
        return not self.failures


def _load_json(path: Path) -> dict[str, Any]:
    return json.loads(path.read_text(encoding="utf-8")) if path.exists() else {}


def _image_size(path: Path) -> tuple[int, int] | None:
    if not path.exists():
        return None
    Image.MAX_IMAGE_PIXELS = None
    with Image.open(path) as img:
        return img.size


def check_site(site_dir: Path) -> QualityReport:
    """Compare the files of a built site with the reference level of detail."""
    failures: list[str] = []
    warnings: list[str] = []

    def require(ok: bool, message: str) -> None:
        if not ok:
            failures.append(message)

    manifest = _load_json(site_dir / "manifest.json")
    if not manifest:
        return QualityReport([f"No manifest.json in {site_dir}"], [])
    bounds = manifest.get("bounds_m", {})
    require(
        [bounds.get(k) for k in ("x_min", "x_max", "y_min", "y_max")]
        == [-HALF_EXTENT_M, HALF_EXTENT_M] * 2,
        f"Detailed area is not the {2 * HALF_EXTENT_M:.0f} m square",
    )
    terrain = manifest.get("layers", {}).get("terrain", {})
    require(terrain.get("cell_size_m") == TERRAIN_CELL_M, "Terrain cell is not 1 m")
    require(
        any(
            str(s.get("dataset", "")).startswith(TERRAIN_SOURCE) for s in terrain.get("sources", [])
        ),
        f"Terrain does not come from {TERRAIN_SOURCE}",
    )

    meta = _load_json(site_dir / "terrain" / "ue_terrain_meta.json")
    require(
        _image_size(site_dir / "terrain" / "ue_landscape_heightmap.png")
        == (HEIGHTMAP_PX, HEIGHTMAP_PX),
        f"Unreal heightmap is missing or not {HEIGHTMAP_PX} px",
    )
    ortho = meta.get("ortho") or {}
    tiles = ortho.get("tiles", [])
    require(ortho.get("tile_resolution_m") == ORTHO_RESOLUTION_M, "Aerial photo is not 20 cm")
    require(
        len(tiles) == ORTHO_TILE_GRID**2 and all((site_dir / t["file"]).exists() for t in tiles),
        f"Expected {ORTHO_TILE_GRID**2} photo detail tiles",
    )
    require(
        _image_size(site_dir / "terrain" / "ortho_overview.png")
        == (ORTHO_OVERVIEW_PX, ORTHO_OVERVIEW_PX),
        f"Photo overview is missing or not {ORTHO_OVERVIEW_PX} px",
    )

    canopy = site_dir / "landcover" / "canopy_height.tif"
    require(canopy.exists(), "No LiDAR canopy height (plants would be guessed from colour)")
    if canopy.exists():
        with rasterio.open(canopy) as ds:
            require(ds.res == (TERRAIN_CELL_M, TERRAIN_CELL_M), "Canopy height cell is not 1 m")
    cover = _load_json(site_dir / "landcover" / "landcover_meta.json")
    require(
        "LiDAR HD" in str(cover.get("provenance", {}).get("plants", "")),
        "Plants are not measured from LiDAR HD",
    )
    require(cover.get("total_instances", 0) > 0, "No vegetation instances")

    overlay_rel = manifest.get("sports", {}).get("paragliding")
    overlay = _load_json(site_dir / overlay_rel) if overlay_rel else {}
    for key in ("launch", "landing"):
        place = meta.get("places", {}).get(key)
        listed = overlay.get(key, {}).get("elevation_ffvl_m")
        require(place is not None, f"No {key} position in ue_terrain_meta.json")
        if place is not None and listed is not None:
            diff = place["up_m"] - listed
            if abs(diff) > ELEVATION_WARNING_M:
                warnings.append(
                    f"{key}: terrain is {diff:+.1f} m from the listed {listed:.0f} m. "
                    "Check the coordinates"
                )
    return QualityReport(failures, warnings)


def print_report(report: QualityReport) -> None:
    for message in report.warnings:
        print(f"  WARNING: {message}")
    for message in report.failures:
        print(f"  FAIL: {message}")
    print("Site detail check: " + ("PASS" if report.passed else "FAIL"))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Check a built site's level of detail")
    parser.add_argument("--site", required=True)
    parser.add_argument("--site-dir", type=Path, default=None)
    args = parser.parse_args(argv)
    report = check_site(args.site_dir or load_site(args.site).package_dir)
    print_report(report)
    return 0 if report.passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
