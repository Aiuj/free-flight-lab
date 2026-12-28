"""One JSON file per site drives the whole build (docs/setup/adding-a-site.md).

Every site gets the same detailed area and resolutions. Only places, names and vegetation limits
come from the definition. The IGN download grids are derived from the launch position.
"""

from __future__ import annotations

import json
import math
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from tools.site_pipeline.acquire_ign import TILE_SIZE_M, IgnTileSpec
from tools.site_pipeline.acquire_ortho import ORTHO_TILE_SIZE_M, OrthoTileSpec
from tools.site_pipeline.frames import SiteFrame

PIPELINE_DIR = Path(__file__).resolve().parent
SITE_DEF_DIR = PIPELINE_DIR / "site_defs"
SITES_DIR = PIPELINE_DIR.parents[1] / "sites"
DEFAULT_SITE_ID = "romaniere-barres-rouges"

# The level of detail of every site (ADR-0018). Unreal materials rely on the 5.2 km square.
HALF_EXTENT_M = 2600.0
MIN_PLACE_MARGIN_M = 200.0

_GRID_MARGIN_M = 40.0  # the ortho reprojection reads this far beyond the site
_LIDAR_SNAP_M = 1000
_ORTHO_SNAP_M = 200


VEGETATION_PROFILES = ("provence", "haute-provence", "alpine")


@dataclass(frozen=True)
class FarArea:
    """Coarser country around the detailed square, in whole blocks of its size (ADR-0022)."""

    blocks_west: int
    blocks_east: int
    blocks_south: int
    blocks_north: int
    lake: str = ""
    # BD TOPO ids (`cleabs`) of landmarks near a landing
    lake_arm: str = ""  # River that the lake backs up into
    bridge: str = ""
    campsite: str = ""

    @property
    def bounds(self) -> tuple[float, float, float, float]:
        """x_min, x_max, y_min, y_max in the site frame."""
        size = 2.0 * HALF_EXTENT_M
        return (
            -HALF_EXTENT_M - self.blocks_west * size,
            HALF_EXTENT_M + self.blocks_east * size,
            -HALF_EXTENT_M - self.blocks_south * size,
            HALF_EXTENT_M + self.blocks_north * size,
        )


@dataclass(frozen=True)
class SiteDefinition:
    """Parsed `site_defs/<id>.json`."""

    id: str
    name: str
    launch: dict[str, Any]
    landing: dict[str, Any]
    excluded_ffvl_records: list[int]
    max_plant_height_m: float
    sources: dict[str, str]
    launches: list[dict[str, Any]] = field(default_factory=list)  # Further places
    landings: list[dict[str, Any]] = field(default_factory=list)
    vegetation: str = "provence"
    region: str = ""
    far: FarArea | None = None
    # Known thermal places and circuits (docs/setup/adding-a-site.md). Positions are estimates.
    thermal_places: list[dict[str, Any]] = field(default_factory=list)
    thermal_top_m: float | None = None
    routes: list[dict[str, Any]] = field(default_factory=list)
    # Large flat meadows on the map, for an outlanding on a circuit. Not official landings.
    open_fields: list[dict[str, Any]] = field(default_factory=list)
    # Middle of the detailed square, when several places must share it. Default: the launch.
    centre: dict[str, float] | None = None
    # Levels that the menu shows as one place: {"id", "name", "main"}.
    place: dict[str, Any] | None = None

    @property
    def wind_from_deg(self) -> float:
        """Wind that suits the launch, which the routes are rated for."""
        return float(self.launch.get("wind_from_deg", 180.0))

    @property
    def frame(self) -> SiteFrame:
        """Local site frame, centred on `centre` or on the launch."""
        at = self.centre or self.launch
        return SiteFrame(float(at["lat_deg"]), float(at["lon_deg"]))

    @property
    def launch_xy(self) -> tuple[float, float]:
        """The main launch in the site frame."""
        return self.frame.wgs84_to_local(
            float(self.launch["lat_deg"]), float(self.launch["lon_deg"])
        )[:2]

    @property
    def package_dir(self) -> Path:
        return SITES_DIR / self.id

    def source_manifest(self, product: str) -> Path:
        """Committed checksum manifest of the `lidar` or `ortho` downloads."""
        return PIPELINE_DIR / self.sources.get(product, f"{self.id}_{product}_sources.json")


def load_site(site: str | Path = DEFAULT_SITE_ID) -> SiteDefinition:
    """Load a site by id, or from the path of a definition file."""
    path = Path(site) if str(site).endswith(".json") else SITE_DEF_DIR / f"{site}.json"
    if not path.exists():
        known = ", ".join(sorted(p.stem for p in SITE_DEF_DIR.glob("*.json")))
        raise FileNotFoundError(f"No site definition {path} (known sites: {known})")
    data = json.loads(path.read_text(encoding="utf-8"))
    if data.get("schema_version") != 0:
        raise ValueError(f"Unsupported site definition schema_version in {path}")
    if not re.fullmatch(r"[a-z0-9][a-z0-9-]*", data["id"]):
        raise ValueError(f"Site id must be lowercase letters, digits and dashes: {data['id']!r}")
    for place in ("launch", "landing"):
        for key in ("name", "lat_deg", "lon_deg", "elevation_ffvl_m"):
            if key not in data[place]:
                raise ValueError(f"{path.name}: {place} is missing {key!r}")

    vegetation = data.get("vegetation", "provence")
    if vegetation not in VEGETATION_PROFILES:
        raise ValueError(f"{path.name}: unknown vegetation profile {vegetation!r}")
    far = FarArea(**data["far"]) if "far" in data else None
    if far is not None:
        blocks = (far.blocks_west + far.blocks_east, far.blocks_south + far.blocks_north)
        if blocks[0] != blocks[1] or blocks[0] < 1:
            raise ValueError(f"{path.name}: the far area must be a square of blocks")

    site_def = SiteDefinition(
        id=data["id"],
        name=data["name"],
        launch=data["launch"],
        landing=data["landing"],
        excluded_ffvl_records=list(data.get("excluded_ffvl_records", [])),
        max_plant_height_m=float(data.get("max_plant_height_m", 30.0)),
        sources=dict(data.get("sources", {})),
        launches=list(data.get("launches", [])),
        landings=list(data.get("landings", [])),
        vegetation=vegetation,
        region=data.get("region", ""),
        far=far,
        thermal_places=list(data.get("thermal_places", [])),
        thermal_top_m=data.get("thermal_top_m"),
        routes=list(data.get("routes", [])),
        open_fields=list(data.get("open_fields", [])),
        centre=data.get("centre"),
        place=data.get("place"),
    )
    for key in ("launch", "landing"):
        place = data[key]
        east, north, _ = site_def.frame.wgs84_to_local(
            float(place["lat_deg"]), float(place["lon_deg"])
        )
        if max(abs(east), abs(north)) > HALF_EXTENT_M - MIN_PLACE_MARGIN_M:
            raise ValueError(
                f"{site_def.id}: the {key} is {math.hypot(east, north):.0f} m from the centre and "
                f"does not fit in the {2 * HALF_EXTENT_M / 1000:.1f} km detailed square"
            )
    x_min, x_max, y_min, y_max = (
        far.bounds if far else (-HALF_EXTENT_M, HALF_EXTENT_M, -HALF_EXTENT_M, HALF_EXTENT_M)
    )
    for place in (*site_def.launches, *site_def.landings):
        e, n, _ = site_def.frame.wgs84_to_local(float(place["lat_deg"]), float(place["lon_deg"]))
        m = MIN_PLACE_MARGIN_M
        if not (x_min + m < e < x_max - m and y_min + m < n < y_max - m):
            raise ValueError(f"{site_def.id}: {place['name']} is outside the site")
    return site_def


def _l93_bounds(site: SiteDefinition) -> tuple[float, float, float, float]:
    """Lambert-93 box (e_min, n_min, e_max, n_max) around the site square and its margin."""
    corners = [
        site.frame.local_to_lambert93(x, y)
        for x in (-HALF_EXTENT_M, HALF_EXTENT_M)
        for y in (-HALF_EXTENT_M, HALF_EXTENT_M)
    ]
    return (
        min(c[0] for c in corners) - _GRID_MARGIN_M,
        min(c[1] for c in corners) - _GRID_MARGIN_M,
        max(c[0] for c in corners) + _GRID_MARGIN_M,
        max(c[1] for c in corners) + _GRID_MARGIN_M,
    )


def _grid(site: SiteDefinition, tile_m: int, snap_m: int) -> list[tuple[int, int, int, int]]:
    """(tx, ty, e_min, n_min) of the square tiles that cover the site."""
    e0, n0, e1, n1 = _l93_bounds(site)
    start_e = math.floor(e0 / snap_m) * snap_m
    start_n = math.floor(n0 / snap_m) * snap_m
    return [
        (tx, ty, start_e + tx * tile_m, start_n + ty * tile_m)
        for ty in range(math.ceil((n1 - start_n) / tile_m))
        for tx in range(math.ceil((e1 - start_e) / tile_m))
    ]


def lidar_tile_specs(site: SiteDefinition) -> list[IgnTileSpec]:
    return [
        IgnTileSpec(f"l93_{e}_{n}", tx, ty, e, n, e + TILE_SIZE_M, n + TILE_SIZE_M)
        for tx, ty, e, n in _grid(site, TILE_SIZE_M, _LIDAR_SNAP_M)
    ]


def ortho_tile_specs(site: SiteDefinition) -> list[OrthoTileSpec]:
    size = ORTHO_TILE_SIZE_M
    return [
        OrthoTileSpec(f"bdortho_20cm_l93_{e}_{n}.jpg", tx, ty, e, n, e + size, n + size)
        for tx, ty, e, n in _grid(site, size, _ORTHO_SNAP_M)
    ]
