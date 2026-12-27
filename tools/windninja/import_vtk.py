"""Import WindNinja 4.0.0 VTK 3D StructuredGrid outputs into .wsgrid v0 in the site frame (P0-F3).

Verified against real WindNinja 4.0.0 mass-and-momentum VTK output in F2:
- Mesh type: vtkStructuredGrid with dimensions (nx, ny, nz), C-order reshape (nz, ny, nx, 3).
- Horizontal coordinates (x, y): DEM CRS (EPSG:32631 UTM Zone 31N), metres.
- Vertical coordinate z: orthometric elevation MSL (NGF-IGN69), metres.
- Point array: `wind_vectors` (N, 3) = (u_east_crs, v_north_crs, w_up) in m/s.
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import pyproj
import pyvista as pv

from tools.site_pipeline.frames import SiteFrame
from tools.site_pipeline.terrain import TerrainProvider
from tools.windninja.wsgrid import WsGrid, WsGridMetadata

WINDNINJA_IMPORT_AGL_LEVELS_M: tuple[float, ...] = (
    5.0,
    10.0,
    20.0,
    30.0,
    50.0,
    75.0,
    100.0,
    150.0,
    200.0,
    300.0,
)


@dataclass(frozen=True)
class VtkAgreementStats:
    """Comparison between direct VTK reads and imported .wsgrid samples."""

    num_samples: int
    rmse_u_ms: float
    rmse_v_ms: float
    rmse_w_ms: float
    max_abs_w_err_ms: float


class VtkWindVolume:
    """Fast direct sampler for a WindNinja 4.0.0 StructuredGrid VTK file."""

    def __init__(
        self,
        mesh: pv.StructuredGrid,
        *,
        src_epsg: int = 32631,
        site_frame: SiteFrame | None = None,
        vector_array_name: str = "wind_vectors",
    ) -> None:
        if not isinstance(mesh, pv.StructuredGrid):
            raise TypeError(f"Expected StructuredGrid, got {type(mesh).__name__}")
        if vector_array_name not in mesh.point_data:
            raise KeyError(
                f"Array {vector_array_name!r} not found in VTK point_data "
                f"(available: {list(mesh.point_data.keys())})"
            )

        nx, ny, nz = (int(d) for d in mesh.dimensions)
        self.nx = nx
        self.ny = ny
        self.nz = nz
        self.pts = np.asarray(mesh.points, dtype=np.float64).reshape((nz, ny, nx, 3))
        self.vecs = np.asarray(mesh.point_data[vector_array_name], dtype=np.float64).reshape(
            (nz, ny, nx, 3)
        )

        # Regular horizontal grid in source CRS
        self.x_min = float(self.pts[0, 0, 0, 0])
        self.y_min = float(self.pts[0, 0, 0, 1])
        self.dx = float(self.pts[0, 0, 1, 0] - self.pts[0, 0, 0, 0]) if nx > 1 else 1.0
        self.dy = float(self.pts[0, 1, 0, 1] - self.pts[0, 0, 0, 1]) if ny > 1 else 1.0
        self.x_max = self.x_min + self.dx * (nx - 1)
        self.y_max = self.y_min + self.dy * (ny - 1)

        self.src_epsg = src_epsg
        self.site_frame = site_frame
        self._site_to_src: pyproj.Transformer | None = None
        # Rotation matrix (2x2) mapping horizontal (u_src, v_src) -> (u_site, v_site)
        self._rot_2d = np.eye(2, dtype=np.float64)

        if site_frame is not None:
            src_crs = pyproj.CRS.from_epsg(src_epsg)
            self._site_to_src = pyproj.Transformer.from_crs(site_frame.crs, src_crs, always_xy=True)
            src_to_site = pyproj.Transformer.from_crs(src_crs, site_frame.crs, always_xy=True)
            cx_src, cy_src = self._site_to_src.transform(0.0, 0.0)
            # Finite-difference Jacobian for exact local vector rotation
            ex_x, ex_y = src_to_site.transform(cx_src + 100.0, cy_src)
            ey_x, ey_y = src_to_site.transform(cx_src, cy_src + 100.0)
            u_hat = np.array([ex_x, ex_y], dtype=np.float64)
            u_hat /= np.linalg.norm(u_hat)
            v_hat = np.array([ey_x, ey_y], dtype=np.float64)
            v_hat /= np.linalg.norm(v_hat)
            self._rot_2d = np.column_stack([u_hat, v_hat])

    @classmethod
    def from_file(
        cls,
        vtk_path: Path | str,
        *,
        src_epsg: int = 32631,
        site_frame: SiteFrame | None = None,
    ) -> VtkWindVolume:
        mesh = pv.read(str(vtk_path))
        return cls(mesh, src_epsg=src_epsg, site_frame=site_frame)

    def _sample_column_z(self, iy: int, ix: int, z_msl: float) -> np.ndarray:
        z_col = self.pts[:, iy, ix, 2]
        if z_msl <= z_col[0]:
            return self.vecs[0, iy, ix]
        if z_msl >= z_col[-1]:
            return self.vecs[-1, iy, ix]
        iz1 = int(np.searchsorted(z_col, z_msl, side="right"))
        iz1 = min(max(iz1, 1), self.nz - 1)
        iz0 = iz1 - 1
        dz = z_col[iz1] - z_col[iz0]
        tz = 0.0 if dz <= 0.0 else (z_msl - z_col[iz0]) / dz
        return self.vecs[iz0, iy, ix] * (1.0 - tz) + self.vecs[iz1, iy, ix] * tz

    def sample_src_crs(self, x_src: float, y_src: float, z_msl: float) -> np.ndarray:
        """Trilinearly interpolate (u, v, w) in source CRS at (x_src, y_src, z_msl)."""
        fx = min(max((x_src - self.x_min) / self.dx, 0.0), float(self.nx - 1))
        fy = min(max((y_src - self.y_min) / self.dy, 0.0), float(self.ny - 1))
        ix0 = min(int(math.floor(fx)), self.nx - 2)
        iy0 = min(int(math.floor(fy)), self.ny - 2)
        tx = fx - ix0
        ty = fy - iy0

        v00 = self._sample_column_z(iy0, ix0, z_msl)
        v10 = self._sample_column_z(iy0, ix0 + 1, z_msl)
        v01 = self._sample_column_z(iy0 + 1, ix0, z_msl)
        v11 = self._sample_column_z(iy0 + 1, ix0 + 1, z_msl)

        v0 = v00 * (1.0 - tx) + v10 * tx
        v1 = v01 * (1.0 - tx) + v11 * tx
        return v0 * (1.0 - ty) + v1 * ty

    def sample_site(self, x_site: float, y_site: float, z_msl: float) -> tuple[float, float, float]:
        """Sample (u_east, v_north, w_up) in local site frame at (x_site, y_site, z_msl)."""
        if self._site_to_src is None:
            raise RuntimeError("VtkWindVolume was constructed without a site_frame")
        x_src, y_src = self._site_to_src.transform(x_site, y_site)
        v_src = self.sample_src_crs(float(x_src), float(y_src), z_msl)
        uv_site = self._rot_2d @ v_src[:2]
        return (float(uv_site[0]), float(uv_site[1]), float(v_src[2]))


def import_windninja_vtk_to_wsgrid(
    vtk_path: Path | str,
    terrain: TerrainProvider,
    *,
    case_id: str,
    from_deg: float,
    speed_ms: float,
    ref_height_agl_m: float = 10.0,
    src_epsg: int = 32631,
    spacing_m: float = 50.0,
    half_extent_m: float | None = None,
    agl_levels_m: tuple[float, ...] = WINDNINJA_IMPORT_AGL_LEVELS_M,
    generator: str = "WindNinja 4.0.0 momentum",
    generator_version: str = "4.0.0",
) -> tuple[WsGrid, VtkAgreementStats]:
    """Import a WindNinja 4.0.0 VTK StructuredGrid into a terrain-following `.wsgrid` v0."""
    vol = VtkWindVolume.from_file(vtk_path, src_epsg=src_epsg, site_frame=terrain.frame)

    if half_extent_m is None:
        half_extent_m = min(
            abs(terrain.x_min), abs(terrain.x_max), abs(terrain.y_min), abs(terrain.y_max)
        )
        # Stay cleanly inside the VTK mesh footprint (inset by 100 m margin for UTM rotation)
        half_extent_m = min(half_extent_m, 2400.0)

    nx = int(round((2.0 * half_extent_m) / spacing_m)) + 1
    ny = int(round((2.0 * half_extent_m) / spacing_m)) + 1
    nz = len(agl_levels_m)

    xs = np.linspace(-half_extent_m, half_extent_m, nx)
    ys = np.linspace(-half_extent_m, half_extent_m, ny)
    vectors = np.empty((nz, ny, nx, 3), dtype="<f4")

    # Pre-sample terrain heights on the wind grid
    z_terr = np.empty((ny, nx), dtype=np.float64)
    for iy, y in enumerate(ys):
        for ix, x in enumerate(xs):
            z_terr[iy, ix] = terrain.sample(float(x), float(y)).height_m

    for iy, y in enumerate(ys):
        for ix, x in enumerate(xs):
            zt = float(z_terr[iy, ix])
            for iz, agl in enumerate(agl_levels_m):
                u, v, w = vol.sample_site(float(x), float(y), zt + float(agl))
                vectors[iz, iy, ix, 0] = u
                vectors[iz, iy, ix, 1] = v
                vectors[iz, iy, ix, 2] = w

    meta = WsGridMetadata(
        schema_version=0,
        case_id=case_id,
        from_deg=from_deg,
        speed_ms=speed_ms,
        ref_height_agl_m=ref_height_agl_m,
        stability="neutral",
        generator=generator,
        generator_version=generator_version,
        x_min=-half_extent_m,
        y_min=-half_extent_m,
        dx=spacing_m,
        dy=spacing_m,
        nx=nx,
        ny=ny,
        agl_levels_m=agl_levels_m,
        note=(
            f"Imported from WindNinja VTK ({Path(vtk_path).name}, EPSG:{src_epsg}) "
            "into local site Transverse Mercator frame. On steep slopes, horizontal "
            "interpolation along terrain-following AGL layers mixes different absolute elevations."
        ),
    )
    wsgrid = WsGrid(meta, vectors)

    # Verify imported .wsgrid vs direct VTK reads at interior points (P0-F3 done-when check)
    check_xy = np.linspace(-half_extent_m * 0.6, half_extent_m * 0.6, 5)
    check_agls = (20.0, 50.0, 100.0)
    du_list: list[float] = []
    dv_list: list[float] = []
    dw_list: list[float] = []
    for y in check_xy:
        for x in check_xy:
            zt = terrain.sample(float(x), float(y)).height_m
            for agl in check_agls:
                u_vtk, v_vtk, w_vtk = vol.sample_site(float(x), float(y), zt + agl)
                u_ws, v_ws, w_ws = wsgrid.sample_agl(float(x), float(y), agl)
                du_list.append(u_ws - u_vtk)
                dv_list.append(v_ws - v_vtk)
                dw_list.append(w_ws - w_vtk)

    du = np.asarray(du_list)
    dv = np.asarray(dv_list)
    dw = np.asarray(dw_list)
    stats = VtkAgreementStats(
        num_samples=len(dw_list),
        rmse_u_ms=float(np.sqrt(np.mean(du * du))),
        rmse_v_ms=float(np.sqrt(np.mean(dv * dv))),
        rmse_w_ms=float(np.sqrt(np.mean(dw * dw))),
        max_abs_w_err_ms=float(np.max(np.abs(dw))),
    )
    return wsgrid, stats
