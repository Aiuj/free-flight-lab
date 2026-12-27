"""Update the launches and landings of a built site, and check that each launch faces its wind.

Usage:
    uv run python -m tools.site_pipeline.places --site <id> [--check-only]

A changed place or orientation in the site definition needs no new download or terrain build: only
`sports/paragliding/overlay.json` and, with a far area, `terrain/far_meta.json` name the places.
Propose the routes again afterwards, because they are rated for the wind of the main launch.
"""

from __future__ import annotations

import argparse
import json
import math

from tools.site_pipeline.far import _places
from tools.site_pipeline.site_def import SiteDefinition, load_site
from tools.site_pipeline.terrain import TerrainProvider

MAX_CROSSWIND_DEG = 10.0  # Between the run and the wind that suits the launch
MAX_ACROSS_SLOPE_DEG = 30.0  # Between the run and the steepest way down
SLOPE_RADIUS_M = 15.0


def angle_between(a_deg: float, b_deg: float) -> float:
    return abs(math.remainder(a_deg - b_deg, 360.0))


def in_sector(deg: float, sector: list[float]) -> bool:
    """`sector` goes clockwise from its first bearing to its second."""
    return (deg - sector[0]) % 360.0 <= (sector[1] - sector[0]) % 360.0


def downhill_deg(terrain: TerrainProvider, x: float, y: float) -> float:
    r = SLOPE_RADIUS_M
    east = terrain.height(x - r, y) - terrain.height(x + r, y)
    north = terrain.height(x, y - r) - terrain.height(x, y + r)
    return math.degrees(math.atan2(east, north)) % 360.0


def launch_problems(site: SiteDefinition, terrain: TerrainProvider) -> list[str]:
    """What is wrong with the launches that name an orientation, in words."""
    out = []
    for p in (site.launch, *site.launches):
        if "heading_deg" not in p:
            continue
        name = p.get("short_name", p["name"])
        run = float(p["heading_deg"])
        wind = float(p.get("wind_from_deg", run))
        x, y, _ = site.frame.wgs84_to_local(float(p["lat_deg"]), float(p["lon_deg"]))
        down = downhill_deg(terrain, x, y)
        if angle_between(run, wind) > MAX_CROSSWIND_DEG:
            out.append(f"{name}: runs to {run:.0f} deg in a wind from {wind:.0f} deg")
        if angle_between(run, down) > MAX_ACROSS_SLOPE_DEG:
            out.append(f"{name}: runs to {run:.0f} deg but the slope goes down to {down:.0f} deg")
        if "wind_sector_deg" in p and not in_sector(wind, p["wind_sector_deg"]):
            out.append(f"{name}: wind from {wind:.0f} deg is outside its published sector")
    return out


def refresh_places(site: SiteDefinition, terrain: TerrainProvider) -> None:
    overlay_path = site.package_dir / "sports" / "paragliding" / "overlay.json"
    overlay = json.loads(overlay_path.read_text(encoding="utf-8"))
    overlay |= {"launch": site.launch, "landing": site.landing}
    if site.launches or site.landings:
        overlay |= {"launches": site.launches, "landings": site.landings}
    overlay_path.write_text(json.dumps(overlay, indent=2) + "\n", encoding="utf-8")
    meta_path = site.package_dir / "terrain" / "far_meta.json"
    if meta_path.is_file():
        meta = json.loads(meta_path.read_text(encoding="utf-8")) | _places(site, terrain)
        meta_path.write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Update and check the places of a built site")
    parser.add_argument("--site", required=True)
    parser.add_argument("--check-only", action="store_true")
    args = parser.parse_args(argv)
    site = load_site(args.site)
    terrain = TerrainProvider.from_site_dir(site.package_dir, verify_checksums=False)
    problems = launch_problems(site, terrain)
    for problem in problems:
        print(problem)
    if problems:
        return 1
    if not args.check_only:
        refresh_places(site, terrain)
    print(f"{site.id}: every launch faces its wind and runs down its slope")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
