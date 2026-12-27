"""Regular height grid of a site with fast sampling."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from tools.site_pipeline.terrain import TerrainProvider
from tools.site_pipeline.ue_terrain import sample_terrain_grid_vectorized


@dataclass(frozen=True)
class HeightGrid:
    """Heights on a regular grid, z[iy, ix] with iy to the north."""

    x_min: float
    y_min: float
    step_m: float
    z: np.ndarray

    @classmethod
    def from_terrain(cls, terrain: TerrainProvider, step_m: float = 20.0) -> HeightGrid:
        if terrain.far_bounds != (terrain.x_min, terrain.x_max, terrain.y_min, terrain.y_max):
            return cls._from_mixed_tiles(terrain, step_m)
        cell = terrain.cell_size_m
        stride = max(1, round(step_m / cell))
        nx = round((terrain.x_max - terrain.x_min) / cell) + 1
        ny = round((terrain.y_max - terrain.y_min) / cell) + 1
        full = np.zeros((ny, nx), dtype=np.float64)
        for tile in terrain.tiles:
            ix = round((tile.x_min - terrain.x_min) / cell)
            iy = round((tile.y_min - terrain.y_min) / cell)
            heights = tile.data_u16[::-1].astype(np.float64)
            full[iy : iy + tile.ny, ix : ix + tile.nx] = (
                heights * tile.height_scale_m + tile.height_offset_m
            )
        return cls(terrain.x_min, terrain.y_min, cell * stride, full[::stride, ::stride])

    @classmethod
    def _from_mixed_tiles(cls, terrain: TerrainProvider, step_m: float) -> HeightGrid:
        """Whole far area. Grid points lie on the vertices of every tile."""
        x_min, x_max, y_min, y_max = terrain.far_bounds
        xs = np.arange(x_min, x_max + 0.5 * step_m, step_m)
        ys = np.arange(y_max, y_min - 0.5 * step_m, -step_m)
        return cls(x_min, y_min, step_m, sample_terrain_grid_vectorized(terrain, xs, ys)[::-1])

    @property
    def xs(self) -> np.ndarray:
        return self.x_min + self.step_m * np.arange(self.z.shape[1])

    @property
    def ys(self) -> np.ndarray:
        return self.y_min + self.step_m * np.arange(self.z.shape[0])

    def height(self, x, y) -> np.ndarray:
        """Bilinear height. Positions outside are clamped to the edge."""
        fx = np.clip((np.asarray(x) - self.x_min) / self.step_m, 0.0, self.z.shape[1] - 1.001)
        fy = np.clip((np.asarray(y) - self.y_min) / self.step_m, 0.0, self.z.shape[0] - 1.001)
        ix, iy = fx.astype(int), fy.astype(int)
        u, v = fx - ix, fy - iy
        z = self.z
        return (z[iy, ix] * (1 - u) + z[iy, ix + 1] * u) * (1 - v) + (
            z[iy + 1, ix] * (1 - u) + z[iy + 1, ix + 1] * u
        ) * v
