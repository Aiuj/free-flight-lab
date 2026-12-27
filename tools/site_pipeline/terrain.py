"""16-bit .r16 heightmap tile reader with NW-SE triangle diagonal interpolation
and site endpoint verification (P0 C2, E2, E3).
"""

from __future__ import annotations

import hashlib
import json
import math
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np

from tools.site_pipeline.frames import SiteFrame


@dataclass(frozen=True)
class TerrainSample:
    """Result of querying terrain at a horizontal position (x, y)."""

    height_m: float
    normal: tuple[float, float, float]
    in_bounds: bool


@dataclass(frozen=True)
class TerrainTile:
    """Single 16-bit heightmap tile in north-to-south row order."""

    x_min: float
    x_max: float
    y_min: float
    y_max: float
    cell_size_m: float
    height_scale_m: float
    height_offset_m: float
    data_u16: np.ndarray  # shape (ny, nx), row 0 = y_max (north), row ny-1 = y_min (south)

    @property
    def ny(self) -> int:
        return int(self.data_u16.shape[0])

    @property
    def nx(self) -> int:
        return int(self.data_u16.shape[1])

    def height_at_index(self, row: int, col: int) -> float:
        return float(self.data_u16[row, col]) * self.height_scale_m + self.height_offset_m

    def contains(self, x: float, y: float) -> bool:
        return self.x_min <= x <= self.x_max and self.y_min <= y <= self.y_max

    def sample(self, x: float, y: float) -> TerrainSample:
        """Sample height and surface normal using fixed NW-SE triangle diagonal."""
        if not self.contains(x, y):
            return TerrainSample(height_m=0.0, normal=(0.0, 0.0, 1.0), in_bounds=False)

        fx = (x - self.x_min) / self.cell_size_m
        fy = (y - self.y_min) / self.cell_size_m

        col0 = min(max(int(math.floor(fx)), 0), self.nx - 2)
        iy0 = min(max(int(math.floor(fy)), 0), self.ny - 2)

        u = fx - col0
        v = fy - iy0

        # Row 0 is north (y_max), row (ny - 1) is south (y_min).
        row_south = (self.ny - 1) - iy0
        row_north = row_south - 1

        h_sw = self.height_at_index(row_south, col0)
        h_se = self.height_at_index(row_south, col0 + 1)
        h_nw = self.height_at_index(row_north, col0)
        h_ne = self.height_at_index(row_north, col0 + 1)

        dx = self.cell_size_m
        dy = self.cell_size_m

        # Diagonal runs NW (u=0, v=1) to SE (u=1, v=0): line u + v = 1
        if u + v <= 1.0:
            height = h_sw + u * (h_se - h_sw) + v * (h_nw - h_sw)
            dh_dx = (h_se - h_sw) / dx
            dh_dy = (h_nw - h_sw) / dy
        else:
            height = h_ne + (1.0 - u) * (h_nw - h_ne) + (1.0 - v) * (h_se - h_ne)
            dh_dx = (h_ne - h_nw) / dx
            dh_dy = (h_ne - h_se) / dy

        nx_v = -dh_dx
        ny_v = -dh_dy
        nz_v = 1.0
        inv_len = 1.0 / math.sqrt(nx_v * nx_v + ny_v * ny_v + nz_v * nz_v)
        return TerrainSample(
            height_m=height,
            normal=(nx_v * inv_len, ny_v * inv_len, nz_v * inv_len),
            in_bounds=True,
        )


def sha256_file(path: Path) -> str:
    """Compute hex SHA-256 checksum of a file."""
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


class TerrainProvider:
    """Site terrain provider loaded from a manifest v0 directory."""

    def __init__(
        self,
        site_dir: Path,
        manifest: dict[str, Any],
        frame: SiteFrame,
        tiles: list[TerrainTile],
    ) -> None:
        self.site_dir = site_dir
        self.manifest = manifest
        self.frame = frame
        self.tiles = tiles
        bounds = manifest["bounds_m"]
        # The detailed square. `far_bounds` also covers the coarser tiles, if there are any.
        self.x_min = float(bounds["x_min"])
        self.x_max = float(bounds["x_max"])
        self.y_min = float(bounds["y_min"])
        self.y_max = float(bounds["y_max"])
        far = manifest.get("far_bounds_m", bounds)
        self.far_bounds = tuple(float(far[k]) for k in ("x_min", "x_max", "y_min", "y_max"))
        terrain_meta = manifest["layers"]["terrain"]
        self.cell_size_m = float(terrain_meta["cell_size_m"])
        self.height_scale_m = float(terrain_meta["height_scale_m"])
        self.height_offset_m = float(terrain_meta["height_offset_m"])

    @classmethod
    def from_site_dir(cls, site_dir: Path | str, verify_checksums: bool = True) -> TerrainProvider:
        site_path = Path(site_dir)
        manifest_path = site_path / "manifest.json"
        if not manifest_path.exists():
            raise FileNotFoundError(f"Site manifest not found: {manifest_path}")

        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        if manifest.get("schema_version") != 0:
            raise ValueError(
                f"Unsupported manifest schema_version: {manifest.get('schema_version')}"
            )

        origin = manifest["origin"]
        frame = SiteFrame(
            origin_lat_deg=float(origin["lat_deg"]),
            origin_lon_deg=float(origin["lon_deg"]),
            origin_height_m=float(origin.get("height_m", 0.0)),
        )

        layers = manifest.get("layers", {})
        if "terrain" not in layers:
            raise ValueError("Manifest missing required layer: 'terrain'")
        terrain_cfg = layers["terrain"]
        if terrain_cfg.get("triangle_diagonal") != "nw-se":
            raise ValueError(
                f"Unsupported triangle_diagonal: {terrain_cfg.get('triangle_diagonal')}"
            )
        if terrain_cfg.get("row_order") != "north-to-south":
            raise ValueError(f"Unsupported row_order: {terrain_cfg.get('row_order')}")

        cell_size = float(terrain_cfg["cell_size_m"])
        scale = float(terrain_cfg["height_scale_m"])
        offset = float(terrain_cfg["height_offset_m"])

        tiles: list[TerrainTile] = []
        for entry in terrain_cfg["tiles"]:
            tile_file = site_path / entry["file"]
            if not tile_file.exists():
                raise FileNotFoundError(f"Terrain tile not found: {tile_file}")
            if verify_checksums and "sha256" in entry:
                actual = sha256_file(tile_file)
                if actual != entry["sha256"]:
                    raise ValueError(
                        f"Checksum mismatch for {tile_file}: "
                        f"expected {entry['sha256']}, got {actual}"
                    )
            nx = int(entry["nx"])
            ny = int(entry["ny"])
            raw = np.fromfile(tile_file, dtype="<u2")
            if raw.size != nx * ny:
                raise ValueError(
                    f"Tile {tile_file} size mismatch: expected {nx * ny} uint16 values, got {raw.size}"
                )
            tiles.append(
                TerrainTile(
                    x_min=float(entry["x_min"]),
                    x_max=float(entry["x_max"]),
                    y_min=float(entry["y_min"]),
                    y_max=float(entry["y_max"]),
                    # Coarser tiles around the detailed square carry their own values (ADR-0022).
                    cell_size_m=float(entry.get("cell_size_m", cell_size)),
                    height_scale_m=float(entry.get("height_scale_m", scale)),
                    height_offset_m=float(entry.get("height_offset_m", offset)),
                    data_u16=raw.reshape((ny, nx)),
                )
            )

        return cls(site_dir=site_path, manifest=manifest, frame=frame, tiles=tiles)

    def sample(self, x: float, y: float) -> TerrainSample:
        """Query terrain height and normal at local site coordinates (x, y)."""
        for tile in self.tiles:  # Finest first
            if tile.contains(x, y):
                return tile.sample(x, y)
        return TerrainSample(height_m=0.0, normal=(0.0, 0.0, 1.0), in_bounds=False)

    def height(self, x: float, y: float) -> float:
        """Return terrain height at (x, y), raising ValueError if out of bounds."""
        s = self.sample(x, y)
        if not s.in_bounds:
            raise ValueError(f"Position ({x:.2f}, {y:.2f}) is outside terrain bounds")
        return s.height_m

    def sample_points(self, xs: np.ndarray, ys: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """Sample terrain heights and in_bounds flags for arrays of (x, y) coordinates."""
        xs_arr = np.asarray(xs, dtype=np.float64)
        ys_arr = np.asarray(ys, dtype=np.float64)
        heights = np.empty_like(xs_arr, dtype=np.float64)
        in_bounds = np.empty_like(xs_arr, dtype=bool)
        for idx in np.ndindex(xs_arr.shape):
            s = self.sample(float(xs_arr[idx]), float(ys_arr[idx]))
            heights[idx] = s.height_m
            in_bounds[idx] = s.in_bounds
        return heights, in_bounds

    def elevation_grid(
        self, step_m: float | None = None
    ) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """Return (xs_1d, ys_1d, Z_2d) with Z_2d[iy, ix] = height(xs[ix], ys[iy])."""
        step = step_m if step_m is not None else self.cell_size_m
        nx = int(round((self.x_max - self.x_min) / step)) + 1
        ny = int(round((self.y_max - self.y_min) / step)) + 1
        xs = np.linspace(self.x_min, self.x_max, nx)
        ys = np.linspace(self.y_min, self.y_max, ny)
        xx, yy = np.meshgrid(xs, ys)
        zz, _ = self.sample_points(xx, yy)
        return xs, ys, zz


@dataclass(frozen=True)
class EndpointCheckResult:
    """Comparison of launch/landing overlay coordinates against the terrain model (P0 E3)."""

    launch_xy: tuple[float, float]
    launch_terrain_m: float
    launch_ffvl_m: float
    launch_syride_m: float
    launch_diff_ffvl_m: float
    launch_diff_syride_m: float
    launch_patch_min_m: float
    launch_patch_max_m: float
    landing_xy: tuple[float, float]
    landing_terrain_m: float
    landing_ffvl_m: float
    landing_diff_ffvl_m: float
    distance_m: float
    elevation_drop_m: float


def check_endpoints(site_dir: Path | str, patch_radius_m: float = 30.0) -> EndpointCheckResult:
    """Check FFVL launch 1875 (vs 251 m / Syride 260 m) and landing 1876 (vs 109 m)."""
    site_path = Path(site_dir)
    terrain = TerrainProvider.from_site_dir(site_path)
    overlay_rel = terrain.manifest["sports"]["paragliding"]
    overlay = json.loads((site_path / overlay_rel).read_text(encoding="utf-8"))

    launch = overlay["launch"]
    landing = overlay["landing"]

    lx, ly, _ = terrain.frame.wgs84_to_local(
        float(launch["lat_deg"]), float(launch["lon_deg"]), 0.0
    )
    land_x, land_y, _ = terrain.frame.wgs84_to_local(
        float(landing["lat_deg"]), float(landing["lon_deg"]), 0.0
    )

    launch_sample = terrain.sample(lx, ly)
    landing_sample = terrain.sample(land_x, land_y)
    if not launch_sample.in_bounds or not landing_sample.in_bounds:
        raise ValueError("Launch or landing endpoint is outside terrain bounds")

    # Sample a small disc around launch to report terrain elevation range
    angles = np.linspace(0.0, 2.0 * math.pi, 16, endpoint=False)
    radii = [0.0, patch_radius_m * 0.5, patch_radius_m]
    patch_heights = [launch_sample.height_m]
    for r in radii[1:]:
        for a in angles:
            s = terrain.sample(lx + r * math.cos(a), ly + r * math.sin(a))
            if s.in_bounds:
                patch_heights.append(s.height_m)

    launch_ffvl = float(launch["elevation_ffvl_m"])
    launch_syride = float(launch["elevation_syride_m"])
    landing_ffvl = float(landing["elevation_ffvl_m"])

    return EndpointCheckResult(
        launch_xy=(lx, ly),
        launch_terrain_m=launch_sample.height_m,
        launch_ffvl_m=launch_ffvl,
        launch_syride_m=launch_syride,
        launch_diff_ffvl_m=launch_sample.height_m - launch_ffvl,
        launch_diff_syride_m=launch_sample.height_m - launch_syride,
        launch_patch_min_m=min(patch_heights),
        launch_patch_max_m=max(patch_heights),
        landing_xy=(land_x, land_y),
        landing_terrain_m=landing_sample.height_m,
        landing_ffvl_m=landing_ffvl,
        landing_diff_ffvl_m=landing_sample.height_m - landing_ffvl,
        distance_m=math.hypot(land_x - lx, land_y - ly),
        elevation_drop_m=launch_sample.height_m - landing_sample.height_m,
    )
