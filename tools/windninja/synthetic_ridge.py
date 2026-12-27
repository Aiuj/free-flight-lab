"""Synthetic terrain-following ridge wind field generator (P0 F5).

Explicitly labelled `"generator": "synthetic"` everywhere so it is never confused
with a real WindNinja solve.
"""

from __future__ import annotations

import math

import numpy as np

from tools.site_pipeline.frames import wind_from_to_velocity
from tools.site_pipeline.synthetic_site import DEFAULT_SYNTHETIC_SITE_DIR
from tools.site_pipeline.terrain import TerrainProvider
from tools.windninja.wsgrid import DEFAULT_AGL_LEVELS_M, WsGrid, WsGridMetadata

DEFAULT_SYNTHETIC_WIND_PATH = (
    DEFAULT_SYNTHETIC_SITE_DIR / "wind" / "southerly_6p5ms_synthetic.wsgrid"
)


def generate_synthetic_ridge_wind(
    terrain: TerrainProvider,
    *,
    from_deg: float = 180.0,
    speed_ms: float = 6.5,
    ref_height_agl_m: float = 10.0,
    spacing_m: float = 50.0,
    agl_levels_m: tuple[float, ...] = DEFAULT_AGL_LEVELS_M,
    case_id: str = "romaniere-synthetic-180deg-6p5ms",
) -> WsGrid:
    """Build a terrain-following synthetic ridge wind field on `terrain`.

    Physical model (explicitly synthetic, P0 F5 baseline):
    - Ambient horizontal air velocity follows a power-law boundary layer profile.
    - Crest speedup boosts horizontal flow over elevated terrain relative to valley floor.
    - Vertical velocity w is driven by terrain-parallel deflection (u_h * dh/dx + v_h * dh/dy),
      decaying exponentially with height AGL (scale height ~180 m).
    - Produces positive ridge lift (w > 0) on the windward slope and gentle sink on the lee.
    """
    nx = int(round((terrain.x_max - terrain.x_min) / spacing_m)) + 1
    ny = int(round((terrain.y_max - terrain.y_min) / spacing_m)) + 1
    nz = len(agl_levels_m)

    xs = np.linspace(terrain.x_min, terrain.x_max, nx)
    ys = np.linspace(terrain.y_min, terrain.y_max, ny)

    # Sample terrain height and gradient on the wind horizontal grid
    z_terr = np.empty((ny, nx), dtype=np.float64)
    dh_dx = np.empty((ny, nx), dtype=np.float64)
    dh_dy = np.empty((ny, nx), dtype=np.float64)

    for iy, y in enumerate(ys):
        for ix, x in enumerate(xs):
            s = terrain.sample(float(x), float(y))
            z_terr[iy, ix] = s.height_m
            # Normal is proportional to (-dh/dx, -dh/dy, 1)
            nz_n = max(s.normal[2], 1e-6)
            dh_dx[iy, ix] = -s.normal[0] / nz_n
            dh_dy[iy, ix] = -s.normal[1] / nz_n

    z_min_terr = float(np.min(z_terr))
    z_span = max(float(np.max(z_terr)) - z_min_terr, 1.0)
    # Normalized elevation [0, 1] for modest crest speedup
    elev_norm = (z_terr - z_min_terr) / z_span

    u0, v0, _ = wind_from_to_velocity(from_deg, speed_ms)
    vectors = np.empty((nz, ny, nx, 3), dtype="<f4")

    for iz, agl in enumerate(agl_levels_m):
        # Power-law boundary layer wind profile
        profile = (max(agl, 2.0) / ref_height_agl_m) ** 0.12
        # Crest speedup decays with height AGL
        speedup = 1.0 + 0.18 * elev_norm * math.exp(-agl / 250.0)
        u_h = u0 * profile * speedup
        v_h = v0 * profile * speedup

        # Terrain-following vertical component decaying with height AGL
        # Slightly enhanced lift factor (1.15) on windward slope to capture ridge convergence
        slope_dot = u_h * dh_dx + v_h * dh_dy
        decay = math.exp(-agl / 180.0)
        w = np.where(slope_dot >= 0.0, 1.15 * slope_dot * decay, 0.75 * slope_dot * decay)

        vectors[iz, :, :, 0] = u_h
        vectors[iz, :, :, 1] = v_h
        vectors[iz, :, :, 2] = w

    meta = WsGridMetadata(
        schema_version=0,
        case_id=case_id,
        from_deg=from_deg,
        speed_ms=speed_ms,
        ref_height_agl_m=ref_height_agl_m,
        stability="neutral",
        generator="synthetic",
        generator_version="synthetic-ridge-v0",
        x_min=terrain.x_min,
        y_min=terrain.y_min,
        dx=spacing_m,
        dy=spacing_m,
        nx=nx,
        ny=ny,
        agl_levels_m=agl_levels_m,
        note=(
            "Explicitly SYNTHETIC terrain-following ridge wind field (P0 F5 baseline). "
            "Not a WindNinja CFD solve; unvalidated estimate."
        ),
    )
    return WsGrid(meta, vectors)


if __name__ == "__main__":
    terr = TerrainProvider.from_site_dir(DEFAULT_SYNTHETIC_SITE_DIR)
    grid = generate_synthetic_ridge_wind(terr)
    bin_p, json_p = grid.save(DEFAULT_SYNTHETIC_WIND_PATH)
    print(f"Saved synthetic ridge wind field: {bin_p} and {json_p}")
