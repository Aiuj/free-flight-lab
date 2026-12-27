"""Every site must be built at the same level of detail (ADR-0018)."""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pyproj
import pytest
import rasterio
from rasterio.transform import from_origin

from tools.site_pipeline.acquire_ign import default_tile_specs
from tools.site_pipeline.acquire_ortho import default_ortho_tile_specs
from tools.site_pipeline.resample_site import height_scale_for, resample_from_mosaic
from tools.site_pipeline.site_def import (
    SITE_DEF_DIR,
    lidar_tile_specs,
    load_site,
    ortho_tile_specs,
)
from tools.site_pipeline.site_quality import check_site
from tools.site_pipeline.ue_terrain import decode_ue_height_m, encode_ue_height_u16, ue_z_scale_for


def _definition(tmp_path: Path, **changes: object) -> Path:
    data = {
        "schema_version": 0,
        "id": "test-alpine",
        "name": "Test alpine site",
        "launch": {"name": "L", "lat_deg": 45.8532, "lon_deg": 6.223, "elevation_ffvl_m": 916},
        "landing": {"name": "A", "lat_deg": 45.8487, "lon_deg": 6.2142, "elevation_ffvl_m": 553},
    } | changes
    path = tmp_path / "test-alpine.json"
    path.write_text(json.dumps(data), encoding="utf-8")
    return path


def test_every_committed_site_definition_loads() -> None:
    for path in SITE_DEF_DIR.glob("*.json"):
        assert load_site(path.stem).id == path.stem


def test_derived_grids_reproduce_the_reference_downloads() -> None:
    site = load_site("romaniere-barres-rouges")
    assert {(s.e_min, s.n_min) for s in lidar_tile_specs(site)} == {
        (s.e_min, s.n_min) for s in default_tile_specs()
    }
    assert ortho_tile_specs(site) == default_ortho_tile_specs()


def test_new_site_grids_cover_the_detailed_square(tmp_path: Path) -> None:
    site = load_site(_definition(tmp_path))
    for specs in (lidar_tile_specs(site), ortho_tile_specs(site)):
        e_min, n_min = min(s.e_min for s in specs), min(s.n_min for s in specs)
        e_max, n_max = max(s.e_max for s in specs), max(s.n_max for s in specs)
        for x in (-2600.0, 2600.0):
            for y in (-2600.0, 2600.0):
                e, n, _ = site.frame.local_to_lambert93(x, y)
                assert e_min < e < e_max and n_min < n < n_max


def test_landing_outside_the_detailed_square_is_rejected(tmp_path: Path) -> None:
    far = {"name": "A", "lat_deg": 45.90, "lon_deg": 6.223, "elevation_ffvl_m": 500}
    with pytest.raises(ValueError, match="does not fit"):
        load_site(_definition(tmp_path, landing=far))


@pytest.mark.parametrize(("max_m", "scale", "z_scale"), [(400, 0.01, 100), (2350, 0.05, 800)])
def test_high_terrain_is_not_clipped(max_m: float, scale: float, z_scale: float) -> None:
    assert height_scale_for(max_m) == scale
    assert ue_z_scale_for(max_m) == z_scale
    decoded = decode_ue_height_m(encode_ue_height_u16(np.array([max_m]), z_scale), z_scale)
    assert abs(decoded[0] - max_m) <= z_scale / 100 / 128


def test_alpine_site_keeps_its_heights_and_utm_zone(tmp_path: Path) -> None:
    """A 1000 m source resamples without clipping, and Annecy gets UTM zone 32."""
    site = load_site(_definition(tmp_path))
    e, n, _ = site.frame.local_to_lambert93(0.0, 0.0)
    resample_from_mosaic(
        np.full((600, 600), 1000.0, dtype=np.float32),
        from_origin(round(e) - 300.0, round(n) + 300.0, 1.0, 1.0),
        site=site,
        site_dir=tmp_path / "site",
        windninja_dem_path=tmp_path / "wn.tif",
        half_extent_m=200.0,
        tiles_per_axis=1,
    )
    manifest = json.loads((tmp_path / "site" / "manifest.json").read_text(encoding="utf-8"))
    terrain = manifest["layers"]["terrain"]
    z = np.fromfile(tmp_path / "site" / "terrain" / "t_0_0.r16", dtype="<u2")
    assert np.allclose(z * terrain["height_scale_m"], 1000.0, atol=0.05)
    with rasterio.open(tmp_path / "wn.tif") as ds:
        assert pyproj.CRS(ds.crs.to_wkt()).to_epsg() == 32632

    report = check_site(tmp_path / "site")
    assert not report.passed
    assert any("LiDAR HD" in f for f in report.failures)
