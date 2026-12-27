"""Tests for tools.site_pipeline: frames, .r16 terrain reader, and endpoint checks."""

from __future__ import annotations

import json
import math
from pathlib import Path

import numpy as np
import pytest

from tools.site_pipeline.frames import (
    ROMANIERE_LANDING_FFVL_ALT_M,
    ROMANIERE_LANDING_LAT_DEG,
    ROMANIERE_LANDING_LON_DEG,
    ROMANIERE_LAUNCH_FFVL_ALT_M,
    ROMANIERE_LAUNCH_LAT_DEG,
    ROMANIERE_LAUNCH_LON_DEG,
    ROMANIERE_LAUNCH_SYRIDE_ALT_M,
    romaniere_site_frame,
    velocity_to_wind_from,
    wind_from_to_velocity,
)
from tools.site_pipeline.synthetic_site import DEFAULT_SYNTHETIC_SITE_DIR
from tools.site_pipeline.terrain import TerrainProvider, TerrainTile, check_endpoints, sha256_file


def test_wgs84_and_lambert93_roundtrip_under_0_1m() -> None:
    frame = romaniere_site_frame()
    test_points = [
        (ROMANIERE_LAUNCH_LAT_DEG, ROMANIERE_LAUNCH_LON_DEG, ROMANIERE_LAUNCH_FFVL_ALT_M),
        (ROMANIERE_LANDING_LAT_DEG, ROMANIERE_LANDING_LON_DEG, ROMANIERE_LANDING_FFVL_ALT_M),
        (43.7250, 5.0150, 420.5),
        (43.6800, 4.9500, 95.2),
    ]
    for lat, lon, h in test_points:
        x, y, z = frame.wgs84_to_local(lat, lon, h)
        lat2, lon2, h2 = frame.local_to_wgs84(x, y, z)
        x2, y2, z2 = frame.wgs84_to_local(lat2, lon2, h2)
        assert math.hypot(x2 - x, y2 - y) < 0.1
        assert abs(z2 - z) < 1e-9

        e, n, h_l93 = frame.local_to_lambert93(x, y, z)
        x3, y3, z3 = frame.lambert93_to_local(e, n, h_l93)
        assert math.hypot(x3 - x, y3 - y) < 0.1
        assert abs(z3 - z) < 1e-9


def test_wind_direction_conventions() -> None:
    # From north (0 deg) -> blows south (negative y)
    u, v, w = wind_from_to_velocity(0.0, 10.0)
    assert abs(u) < 1e-12
    assert abs(v + 10.0) < 1e-12
    assert w == 0.0

    # From south (180 deg) -> blows north (positive y)
    u, v, _ = wind_from_to_velocity(180.0, 6.5)
    assert abs(u) < 1e-12
    assert abs(v - 6.5) < 1e-12

    # From west (270 deg) -> blows east (positive x)
    u, v, _ = wind_from_to_velocity(270.0, 8.0)
    assert abs(u - 8.0) < 1e-12
    assert abs(v) < 1e-12

    for deg in (0.0, 45.0, 90.0, 180.0, 225.0, 315.0):
        u, v, _ = wind_from_to_velocity(deg, 7.5)
        deg2, spd2 = velocity_to_wind_from(u, v)
        assert abs(spd2 - 7.5) < 1e-12
        assert abs((deg2 - deg + 180.0) % 360.0 - 180.0) < 1e-9


def test_terrain_analytic_plane_and_normal() -> None:
    # z(x, y) = 100 + 0.2*x - 0.1*y on [0, 100] x [0, 100], cell_size = 10 m
    nx, ny = 11, 11
    xs = np.linspace(0.0, 100.0, nx)
    ys_n2s = np.linspace(100.0, 0.0, ny)
    xx, yy = np.meshgrid(xs, ys_n2s)
    zz = 100.0 + 0.2 * xx - 0.1 * yy
    scale = 0.01
    u16 = np.rint(zz / scale).astype("<u2")

    tile = TerrainTile(
        x_min=0.0,
        x_max=100.0,
        y_min=0.0,
        y_max=100.0,
        cell_size_m=10.0,
        height_scale_m=scale,
        height_offset_m=0.0,
        data_u16=u16,
    )

    exp_n = np.array([-0.2, 0.1, 1.0])
    exp_n = exp_n / np.linalg.norm(exp_n)

    # Test points in both lower-left (u+v<=1) and upper-right (u+v>1) NW-SE triangles
    for x, y in [(12.0, 13.0), (18.0, 19.0), (53.5, 47.2), (99.5, 0.5)]:
        s = tile.sample(x, y)
        assert s.in_bounds
        assert abs(s.height_m - (100.0 + 0.2 * x - 0.1 * y)) < 0.02
        assert np.allclose(s.normal, exp_n, atol=1e-3)

    assert not tile.sample(-1.0, 50.0).in_bounds
    assert not tile.sample(50.0, 101.0).in_bounds


def test_terrain_analytic_cone() -> None:
    # Cone centred at (50, 50): z = max(0, 200 - 0.5 * r)
    nx, ny = 21, 21
    xs = np.linspace(0.0, 100.0, nx)
    ys_n2s = np.linspace(100.0, 0.0, ny)
    xx, yy = np.meshgrid(xs, ys_n2s)
    r = np.hypot(xx - 50.0, yy - 50.0)
    zz = np.maximum(0.0, 200.0 - 0.5 * r)
    tile = TerrainTile(
        x_min=0.0,
        x_max=100.0,
        y_min=0.0,
        y_max=100.0,
        cell_size_m=5.0,
        height_scale_m=0.01,
        height_offset_m=0.0,
        data_u16=np.rint(zz / 0.01).astype("<u2"),
    )
    apex = tile.sample(50.0, 50.0)
    assert apex.in_bounds
    assert abs(apex.height_m - 200.0) < 0.02

    mid = tile.sample(70.0, 50.0)
    assert abs(mid.height_m - 190.0) < 0.05


def test_synthetic_site_tile_seam_continuity_and_endpoints() -> None:
    terrain = TerrainProvider.from_site_dir(DEFAULT_SYNTHETIC_SITE_DIR, verify_checksums=True)
    assert len(terrain.tiles) == 4

    # Continuous height across x = 0 and y = 0 tile seams
    eps = 1e-4
    for y in (-500.0, -100.0, 0.0, 250.0):
        h_left = terrain.sample(-eps, y).height_m
        h_right = terrain.sample(+eps, y).height_m
        assert abs(h_left - h_right) < 0.01

    for x in (-400.0, -50.0, 50.0, 400.0):
        h_south = terrain.sample(x, -eps).height_m
        h_north = terrain.sample(x, +eps).height_m
        assert abs(h_south - h_north) < 0.01

    # Out of bounds
    assert not terrain.sample(9999.0, 0.0).in_bounds

    # Endpoint verification (P0 E3)
    ep = check_endpoints(DEFAULT_SYNTHETIC_SITE_DIR)
    assert abs(ep.launch_terrain_m - ROMANIERE_LAUNCH_FFVL_ALT_M) < 0.5
    assert (
        abs(ep.launch_diff_syride_m - (ep.launch_terrain_m - ROMANIERE_LAUNCH_SYRIDE_ALT_M)) < 1e-9
    )
    assert abs(ep.landing_terrain_m - ROMANIERE_LANDING_FFVL_ALT_M) < 0.5
    assert ep.distance_m > 650.0
    assert ep.elevation_drop_m > 135.0


def test_manifest_checksum_mismatch_raises(tmp_path: Path) -> None:
    site = tmp_path / "bad_site"
    (site / "terrain").mkdir(parents=True)
    tile_path = site / "terrain" / "t_0_0.r16"
    np.zeros((3, 3), dtype="<u2").tofile(tile_path)
    manifest = {
        "schema_version": 0,
        "id": "bad-site",
        "origin": {"lat_deg": 43.7, "lon_deg": 4.98, "height_m": 0.0},
        "bounds_m": {"x_min": 0.0, "x_max": 20.0, "y_min": 0.0, "y_max": 20.0},
        "layers": {
            "terrain": {
                "cell_size_m": 10.0,
                "height_scale_m": 0.01,
                "height_offset_m": 0.0,
                "row_order": "north-to-south",
                "triangle_diagonal": "nw-se",
                "tiles": [
                    {
                        "file": "terrain/t_0_0.r16",
                        "nx": 3,
                        "ny": 3,
                        "x_min": 0.0,
                        "x_max": 20.0,
                        "y_min": 0.0,
                        "y_max": 20.0,
                        "sha256": "0" * 64,
                    }
                ],
            }
        },
    }
    (site / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
    assert sha256_file(tile_path) != "0" * 64
    with pytest.raises(ValueError, match="Checksum mismatch"):
        TerrainProvider.from_site_dir(site, verify_checksums=True)
