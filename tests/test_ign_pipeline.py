"""Offline unit tests for A5 (GDAL runtime), E1 (manifest), E2 (resampling), and E3 (endpoints/map pack)."""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pyproj
import rasterio
from rasterio.crs import CRS
from rasterio.transform import from_origin

from tools.site_pipeline.acquire_ign import DEFAULT_SOURCES_MANIFEST, default_tile_specs
from tools.site_pipeline.acquire_lidar import (
    DEFAULT_LIDAR_MANIFEST,
    LIDAR_PRODUCTS,
    lidar_tile_name,
)
from tools.site_pipeline.endpoint_report import generate_endpoint_report
from tools.site_pipeline.frames import romaniere_site_frame
from tools.site_pipeline.resample_site import (
    IGN_PYRAMID_CELL_DEG,
    assemble_epsg2154_mosaic,
    export_canopy_height,
    recover_native_samples,
    resample_from_mosaic,
)
from tools.site_pipeline.synthetic_site import DEFAULT_SYNTHETIC_SITE_DIR


def test_gdal_runtime_on_georeferenced_fixture(tmp_path: Path) -> None:
    """Completes P0-A5: verify Rasterio loads the expected GDAL runtime on a georeferenced GeoTIFF."""
    assert rasterio.__gdal_version__
    major, minor = (int(p) for p in rasterio.__gdal_version__.split(".")[:2])
    assert (major, minor) >= (3, 8)

    tif = tmp_path / "fixture_l93.tif"
    arr = np.full((16, 16), 251.25, dtype=np.float32)
    transform = from_origin(860000.0, 6291250.0, 1.0, 1.0)
    with rasterio.open(
        tif,
        "w",
        driver="GTiff",
        height=16,
        width=16,
        count=1,
        dtype="float32",
        crs=CRS.from_epsg(2154),
        transform=transform,
    ) as dst:
        dst.write(arr, 1)

    with rasterio.open(tif) as src:
        assert src.crs == CRS.from_epsg(2154)
        assert src.width == 16 and src.height == 16
        data = src.read(1)
        assert np.allclose(data, 251.25)


def test_e1_romaniere_sources_manifest_valid() -> None:
    """Verify committed E1 source manifest records all 9 IGN tiles with SHA-256 and licence."""
    assert DEFAULT_SOURCES_MANIFEST.exists()
    manifest = json.loads(DEFAULT_SOURCES_MANIFEST.read_text(encoding="utf-8"))
    assert manifest["schema_version"] == 0
    assert manifest["crs"] == "EPSG:2154"
    assert "5720" in manifest["vertical_datum"]
    assert "Licence Ouverte" in manifest["licence"]

    expected_names = {s.name for s in default_tile_specs()}
    files = manifest["files"]
    assert len(files) == 9
    assert {f["name"] for f in files} == expected_names
    for entry in files:
        assert len(entry["sha256"]) == 64
        assert entry["size_bytes"] > 0


def test_e2_resample_from_synthetic_epsg2154_tiles(tmp_path: Path) -> None:
    """Offline test of E2: assemble 2x2 EPSG:2154 GeoTIFFs -> .r16 tiles + WindNinja UTM31N GeoTIFF."""
    frame = romaniere_site_frame()
    e_center, n_center, _ = frame.local_to_lambert93(0.0, 0.0, 0.0)
    e0 = round(e_center) - 400.0
    n0 = round(n_center) - 400.0

    # Create 2x2 synthetic 400m x 400m tiles at 4 m spacing (100x100 px each) -> 800m x 800m
    tile_paths: list[Path] = []
    for ty in range(2):
        for tx in range(2):
            te = e0 + tx * 400.0
            tn_south = n0 + ty * 400.0
            tn_north = tn_south + 400.0
            xs = te + (np.arange(100) + 0.5) * 4.0
            ys = tn_north - (np.arange(100) + 0.5) * 4.0
            xx, yy = np.meshgrid(xs, ys)
            # Smooth tilted plane: z = 250 + 0.05*(E - e_center) - 0.03*(N - n_center)
            zz = (250.0 + 0.05 * (xx - e_center) - 0.03 * (yy - n_center)).astype(np.float32)

            p = tmp_path / f"src_{tx}_{ty}.tif"
            with rasterio.open(
                p,
                "w",
                driver="GTiff",
                height=100,
                width=100,
                count=1,
                dtype="float32",
                crs=CRS.from_epsg(2154),
                transform=from_origin(te, tn_north, 4.0, 4.0),
            ) as dst:
                dst.write(zz, 1)
            tile_paths.append(p)

    mosaic, transform = assemble_epsg2154_mosaic(tile_paths)
    assert mosaic.shape == (200, 200)

    site_out = tmp_path / "site_out"
    wn_out = tmp_path / "wn_20m.tif"
    rep = resample_from_mosaic(
        mosaic,
        transform,
        frame=frame,
        site_dir=site_out,
        windninja_dem_path=wn_out,
        site_id="romaniere-test",
        half_extent_m=240.0,
        cell_size_m=4.0,
        tiles_per_axis=2,
        windninja_res_m=20.0,
    )

    assert rep.num_tiles == 4
    assert rep.max_horizontal_roundtrip_m < 0.1
    assert rep.max_vertical_diff_m < 0.05
    assert (site_out / "manifest.json").exists()
    assert (site_out / "sports" / "paragliding" / "overlay.json").exists()
    assert wn_out.exists()

    with rasterio.open(wn_out) as wn_ds:
        assert wn_ds.crs == CRS.from_epsg(32631)
        wn_data = wn_ds.read(1)
        assert not np.any(wn_data == wn_ds.nodata)


def test_block_enlarged_ign_source_yields_smooth_terrain(tmp_path: Path) -> None:
    """IGN WMS-R enlarges a 360/2^23 deg lattice by nearest neighbour; the steps must not survive."""
    frame = romaniere_site_frame()
    e_c, n_c, _ = frame.local_to_lambert93(0.0, 0.0, 0.0)
    transform = from_origin(round(e_c) - 300.0, round(n_c) + 300.0, 1.0, 1.0)
    to_geo = pyproj.Transformer.from_crs(2154, 4171, always_xy=True)

    def hill(e: np.ndarray, n: np.ndarray) -> np.ndarray:
        return 250.0 + 0.4 * (n - n_c) + 8.0 * np.sin((e - e_c) / 40.0)

    ee, nn = np.meshgrid(
        transform.c + np.arange(600) + 0.5, transform.f - np.arange(600) - 0.5, indexing="xy"
    )
    lon, lat = to_geo.transform(ee, nn)
    d = IGN_PYRAMID_CELL_DEG
    e_cell, n_cell = to_geo.transform(
        (np.floor(lon / d) + 0.5) * d, (np.floor(lat / d) + 0.5) * d, direction="INVERSE"
    )
    stepped = hill(e_cell, n_cell).astype(np.float32)
    smooth = hill(ee, nn).astype(np.float32)
    assert recover_native_samples(smooth, transform) is None
    assert recover_native_samples(stepped, transform) is not None

    resample_from_mosaic(
        stepped,
        transform,
        frame=frame,
        site_dir=tmp_path / "site",
        windninja_dem_path=tmp_path / "wn.tif",
        site_id="romaniere-test",
        half_extent_m=200.0,
        tiles_per_axis=1,
    )
    z = np.fromfile(tmp_path / "site" / "terrain" / "t_0_0.r16", dtype="<u2").reshape(401, 401)
    z_m = z * 0.01
    axis = np.arange(-200.0, 201.0)
    east, north = np.meshgrid(axis, axis[::-1])
    to_l93 = pyproj.Transformer.from_crs(frame.proj4, 2154, always_xy=True)
    e_l93, n_l93 = to_l93.transform(east, north)
    # The stepped source is wrong by up to about 1 m; the recovered surface is within 5 cm.
    assert np.abs(z_m - hill(e_l93, n_l93)).max() < 0.05


def _write_l93(path: Path, data: np.ndarray, transform: rasterio.Affine) -> Path:
    with rasterio.open(
        path,
        "w",
        driver="GTiff",
        height=data.shape[0],
        width=data.shape[1],
        count=1,
        dtype="float32",
        crs=CRS.from_epsg(2154),
        transform=transform,
        nodata=-9999.0,
    ) as ds:
        ds.write(data.astype(np.float32), 1)
    return path


def test_lidar_sources_manifest_valid() -> None:
    manifest = json.loads(DEFAULT_LIDAR_MANIFEST.read_text(encoding="utf-8"))
    assert manifest["crs"] == "EPSG:2154" and "5720" in manifest["vertical_datum"]
    assert "Licence Ouverte" in manifest["licence"] and manifest["cell_size_m"] == 0.5
    expected = {lidar_tile_name(p, s) for p in LIDAR_PRODUCTS for s in default_tile_specs()}
    assert {f["name"] for f in manifest["files"]} == expected and len(expected) == 18
    assert all(len(f["sha256"]) == 64 and f["nodata_fraction"] == 0.0 for f in manifest["files"])


def test_half_metre_source_keeps_ledges_without_aliasing(tmp_path: Path) -> None:
    """A 3 m ledge stays about as steep as 1 m cells allow, and sub-cell noise is averaged out."""
    frame = romaniere_site_frame()
    e_c, n_c, _ = frame.local_to_lambert93(0.0, 0.0, 0.0)
    transform = from_origin(round(e_c) - 100.0, round(n_c) + 100.0, 0.5, 0.5)
    ledge_e = round(e_c)
    e = transform.c + (np.arange(400) + 0.5) * 0.5
    ledge = np.where(e < ledge_e, 200.0, 203.0)
    noise = 0.4 * (-1.0) ** np.add.outer(np.arange(400), np.arange(400))
    resample_from_mosaic(
        (ledge[None, :] + noise).astype(np.float32),
        transform,
        frame=frame,
        site_dir=tmp_path / "site",
        windninja_dem_path=tmp_path / "wn.tif",
        site_id="romaniere-test",
        half_extent_m=60.0,
        tiles_per_axis=1,
    )
    z = np.fromfile(tmp_path / "site" / "terrain" / "t_0_0.r16", dtype="<u2").reshape(121, 121)
    z_m = z * 0.01
    assert np.abs(z_m[:, :50] - 200.0).max() < 0.05 and np.abs(z_m[:, 71:] - 203.0).max() < 0.05
    middle = z_m[60]
    assert (middle[2:] - middle[:-2]).max() > 2.0  # nearly the full ledge within 2 m
    manifest = json.loads((tmp_path / "site" / "manifest.json").read_text(encoding="utf-8"))
    assert "0.5 m samples" in manifest["layers"]["terrain"]["resampling"]


def test_canopy_height_keeps_the_highest_return_at_its_place(tmp_path: Path) -> None:
    frame = romaniere_site_frame()
    e, n, _ = frame.local_to_lambert93(20.3, -10.4, 0.0)
    transform = from_origin(round(e) - 100.0, round(n) + 100.0, 0.5, 0.5)
    data = np.full((400, 400), -0.2, dtype=np.float32)  # small negatives occur in the product
    data[int((transform.f - n) / 0.5), int((e - transform.c) / 0.5)] = 7.5
    tile = _write_l93(tmp_path / "mnh.tif", data, transform)
    out = export_canopy_height([tile], tmp_path / "site", half_extent_m=40.0)
    with rasterio.open(out) as ds:
        canopy = ds.read(1)
    assert canopy.shape == (80, 80) and canopy.min() == 0.0
    assert canopy.max() == np.float32(7.5)
    rows, cols = np.nonzero(canopy > 5.0)
    assert np.abs(-40.0 + cols + 0.5 - 20.3).max() <= 1.5
    assert np.abs(40.0 - rows - 0.5 + 10.4).max() <= 1.5


def test_e3_endpoint_report_and_map_pack_offline(tmp_path: Path) -> None:
    """Offline test of E3 endpoint report + pilot map pack using synthetic fixture site."""
    out_md = tmp_path / "site-endpoints.md"
    out_png = tmp_path / "pilot_map_pack.png"
    res = generate_endpoint_report(
        site_dir=DEFAULT_SYNTHETIC_SITE_DIR,
        report_path=out_md,
        map_pack_png=out_png,
    )
    assert out_md.exists() and out_md.stat().st_size > 500
    assert out_png.exists() and out_png.stat().st_size > 5000
    text = out_md.read_text(encoding="utf-8")
    assert "pending" in text
    assert "FFVL 1875" in text
    assert "FFVL 1876" in text
    assert abs(res["launch_terrain_m"] - 251.0) < 0.5
