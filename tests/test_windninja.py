"""Tests for tools.windninja: .wsgrid v0 I/O, synthetic ridge lift, and CLI runner."""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pyproj
import pytest
import pyvista as pv
import rasterio

from tools.site_pipeline.synthetic_site import DEFAULT_SYNTHETIC_SITE_DIR
from tools.site_pipeline.terrain import TerrainProvider
from tools.windninja.import_vtk import import_windninja_vtk_to_wsgrid
from tools.windninja.library import dem_epsg
from tools.windninja.runner import (
    WindNinjaConfig,
    find_windninja_cli,
    render_windninja_cfg,
    run_windninja,
)
from tools.windninja.synthetic_ridge import (
    DEFAULT_SYNTHETIC_WIND_PATH,
    generate_synthetic_ridge_wind,
)
from tools.windninja.wsgrid import WsGrid


def test_synthetic_ridge_windward_lift_and_wsgrid_roundtrip(tmp_path: Path) -> None:
    terrain = TerrainProvider.from_site_dir(DEFAULT_SYNTHETIC_SITE_DIR)
    grid = generate_synthetic_ridge_wind(terrain, from_deg=180.0, speed_ms=6.5, spacing_m=50.0)
    assert grid.metadata.generator == "synthetic"

    out_path = tmp_path / "ridge_test.wsgrid"
    bin_path, sidecar_path = grid.save(out_path)
    assert bin_path.exists() and sidecar_path.exists()

    loaded = WsGrid.load(bin_path, verify_checksum=True)
    assert loaded.metadata.generator == "synthetic"
    assert np.array_equal(loaded.vectors, grid.vectors)

    # Windward south-facing slope (y in [-250, -30]) must have positive vertical velocity w > 0
    windward_ws = [loaded.sample_agl(0.0, y, 30.0)[2] for y in (-220.0, -150.0, -100.0, -50.0)]
    assert all(w > 0.5 for w in windward_ws), f"Expected positive windward lift, got {windward_ws}"

    # Lee north-facing slope must have negative vertical velocity w < 0
    lee_w = loaded.sample_agl(0.0, 220.0, 30.0)[2]
    assert lee_w < -0.2

    # Committed fixture loads cleanly with checksum verification
    fixture_grid = WsGrid.load(DEFAULT_SYNTHETIC_WIND_PATH, verify_checksum=True)
    assert fixture_grid.metadata.generator == "synthetic"
    _, _, w_at_slope = fixture_grid.sample(0.0, -120.0, terrain.height(0.0, -120.0) + 30.0, terrain)
    assert w_at_slope > 1.0


def test_windninja_runner_cfg_and_missing_cli(tmp_path: Path) -> None:
    cfg = WindNinjaConfig(
        elevation_file=tmp_path / "dem.tif",
        output_dir=tmp_path / "out",
        input_speed_ms=6.5,
        input_direction_from_deg=180.0,
    )
    rendered = render_windninja_cfg(cfg)
    assert "input_speed = 6.500" in rendered
    assert "momentum_flag = true" in rendered
    assert "," not in rendered  # invariant-culture decimal points

    with pytest.raises(FileNotFoundError, match="X7"):
        run_windninja(cfg, cli_path=tmp_path / "nonexistent_windninja_cli.exe")


def test_cli_override(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    configured = tmp_path / "custom install" / "WindNinja_cli.exe"
    configured.parent.mkdir()
    configured.touch()
    explicit = tmp_path / "other.exe"
    explicit.touch()
    monkeypatch.setenv("WINDSIM_WINDNINJA_CLI", str(configured))
    monkeypatch.setattr("tools.windninja.runner.shutil.which", lambda _: str(explicit))
    assert find_windninja_cli() == configured
    assert find_windninja_cli(explicit) == explicit
    configured.unlink()
    assert find_windninja_cli() is None
    monkeypatch.delenv("WINDSIM_WINDNINJA_CLI")
    assert find_windninja_cli() == explicit


def test_f3_synthetic_vtk_importer_roundtrip(tmp_path: Path) -> None:
    """Offline P0-F3 test: synthetic WindNinja StructuredGrid VTK -> .wsgrid matches direct VTK reads."""
    terrain = TerrainProvider.from_site_dir(DEFAULT_SYNTHETIC_SITE_DIR)
    to_utm = pyproj.Transformer.from_crs(
        terrain.frame.crs, pyproj.CRS.from_epsg(32631), always_xy=True
    )
    to_site = pyproj.Transformer.from_crs(
        pyproj.CRS.from_epsg(32631), terrain.frame.crs, always_xy=True
    )
    cx_utm, cy_utm = to_utm.transform(0.0, 0.0)

    nx, ny, nz = 11, 11, 6
    xs_utm = np.linspace(cx_utm - 500.0, cx_utm + 500.0, nx)
    ys_utm = np.linspace(cy_utm - 500.0, cy_utm + 500.0, ny)
    agls = np.array([0.0, 15.0, 35.0, 75.0, 140.0, 250.0], dtype=np.float64)

    pts = np.empty((nz, ny, nx, 3), dtype=np.float64)
    vecs = np.empty((nz, ny, nx, 3), dtype=np.float64)
    for iy, yu in enumerate(ys_utm):
        for ix, xu in enumerate(xs_utm):
            xs, ys = to_site.transform(float(xu), float(yu))
            zt = terrain.sample(float(xs), float(ys)).height_m
            for iz, agl in enumerate(agls):
                pts[iz, iy, ix] = (xu, yu, zt + agl)
                # Smoothly varying synthetic velocity field
                vecs[iz, iy, ix] = (0.5, 6.0 + 0.005 * agl, 1.2 * np.exp(-agl / 120.0))

    grid = pv.StructuredGrid()
    grid.dimensions = (nx, ny, nz)
    grid.points = pts.reshape((-1, 3))
    grid.point_data["wind_vectors"] = vecs.reshape((-1, 3))
    vtk_path = tmp_path / "synthetic_wn.vtk"
    grid.save(str(vtk_path))

    wsgrid, stats = import_windninja_vtk_to_wsgrid(
        vtk_path,
        terrain,
        case_id="synthetic-vtk-test",
        from_deg=180.0,
        speed_ms=6.0,
        spacing_m=50.0,
        half_extent_m=300.0,
        agl_levels_m=(10.0, 20.0, 50.0, 100.0, 200.0),
    )
    assert wsgrid.metadata.generator == "WindNinja 4.0.0 momentum"
    assert stats.rmse_w_ms < 0.05
    assert stats.max_abs_w_err_ms < 0.15
    assert stats.rmse_u_ms < 0.05
    assert stats.rmse_v_ms < 0.05


def test_directional_library_index(tmp_path: Path) -> None:
    """One case per direction at the reference speed, sorted, with paths relative to the site."""
    from tools.windninja.library import direction_label, write_library_index

    assert direction_label(22.5) == "22p5deg"
    assert direction_label(180.0) == "180deg"
    wind = tmp_path / "wind"
    wind.mkdir()
    for name, deg, speed in [
        ("b", 180.0, 6.0),
        ("a", 337.5, 6.0),
        ("c", 0.0, 6.0),
        ("d", 90.0, 4.0),
    ]:
        (wind / f"{name}.wsgrid.json").write_text(
            json.dumps({"from_deg": deg, "speed_ms": speed}), encoding="utf-8"
        )
    index = json.loads(write_library_index(wind, "x").read_text(encoding="utf-8"))
    assert [c["from_deg"] for c in index["cases"]] == [0.0, 180.0, 337.5]
    assert index["cases"][0]["wsgrid"] == "wind/c.wsgrid"
    assert index["status"] == "estimate"


def write_dem(path: Path, crs: str | None) -> None:
    profile = {"driver": "GTiff", "width": 4, "height": 4, "count": 1, "dtype": "float32"}
    with rasterio.open(path, "w", crs=crs, **profile) as out:
        out.write(np.zeros((1, 4, 4), dtype=np.float32))


@pytest.mark.parametrize("epsg", [32631, 32632])
def test_library_uses_the_zone_of_the_dem(tmp_path: Path, epsg: int) -> None:
    """Annecy lies in UTM zone 32: its grids were read as if they were in zone 31."""
    write_dem(tmp_path / "dem.tif", f"EPSG:{epsg}")
    assert dem_epsg(tmp_path / "dem.tif") == epsg


def test_library_refuses_a_dem_without_projection(tmp_path: Path) -> None:
    write_dem(tmp_path / "dem.tif", None)
    with pytest.raises(ValueError, match="EPSG"):
        dem_epsg(tmp_path / "dem.tif")
