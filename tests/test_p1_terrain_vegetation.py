"""Offline unit & integration tests for P1 BD ORTHO, UE Landscape heightmap, and vegetation."""

from __future__ import annotations

import json
import math
from pathlib import Path

import numpy as np
from PIL import Image

from tools.site_pipeline.acquire_ortho import (
    DEFAULT_ORTHO_SOURCES_MANIFEST,
    IGN_ORTHO_LAYER,
    default_ortho_tile_specs,
)
from tools.site_pipeline.synthetic_site import (
    DEFAULT_SYNTHETIC_SITE_DIR,
    generate_synthetic_romaniere_site,
)
from tools.site_pipeline.terrain import TerrainProvider, sha256_file
from tools.site_pipeline.ue_terrain import (
    UE_Z_ORIGIN_CM,
    UE_Z_SCALE_CM,
    UeLandscapeSpec,
    decode_ue_height_m,
    encode_ue_height_u16,
    export_ue_terrain_and_ortho,
    sample_terrain_grid_vectorized,
)
from tools.site_pipeline.vegetation import (
    CLASS_BARE_ROCK_CLIFF,
    CLASS_DENSE_FOREST,
    CLASS_GARRIGUE_SCRUB,
    CLASS_OPEN_GRASS,
    CLASS_ROAD_BUILT_UP,
    CLASS_SCATTERED_TREES,
    ClearZone,
    building_mask,
    classify_landcover_from_ortho_and_dem,
    generate_site_vegetation,
    plants_from_canopy,
    refine_classes_with_canopy,
    snap_to_photo_crowns,
)


def test_plants_stand_on_photographed_crowns() -> None:
    """Plants near a dark crown move onto it, one per crown, and others stay put."""
    lum = np.full((100, 100), 200.0, dtype=np.float32)
    lum[39:42, 59:62] = 40.0  # crown centred at pixel row 40, column 60
    px = np.array([59.0, 62.0, 20.0])
    py = np.array([60.0, 58.5, 20.0])
    east, north, first = snap_to_photo_crowns(
        px, py, lum, x_min=0.0, x_max=100.0, y_min=0.0, y_max=100.0
    )
    assert np.allclose(east[:2], 60.5) and np.allclose(north[:2], 59.5)
    assert abs(east[2] - 20.0) <= 0.5 and abs(north[2] - 20.0) <= 0.5
    assert first.tolist() == [True, False, True]


def test_lidar_canopy_gives_one_plant_per_crown_and_none_on_roofs() -> None:
    """Trees keep their measured place, height and width; a house carries no tree."""
    canopy = np.zeros((200, 200), dtype=np.float32)
    rr, cc = np.mgrid[0:200, 0:200]
    for r, c, height, radius in ((50, 60, 9.0, 4.0), (120, 40, 6.0, 3.0), (30, 150, 1.5, 1.5)):
        dome = height * np.sqrt(np.maximum(0.0, 1.0 - ((rr - r) ** 2 + (cc - c) ** 2) / radius**2))
        canopy = np.maximum(canopy, dome.astype(np.float32))
    canopy[140:155, 140:155] = 5.0 + 0.4 * np.arange(15, dtype=np.float32)  # a pitched roof
    canopy[100:103, 100:103] = 45.0  # a mast

    bounds = (-100.0, 100.0, -100.0, 100.0)
    classes = np.zeros((200, 200), dtype=np.uint8)
    classes[0:20] = CLASS_DENSE_FOREST  # a wrong guess from colour, where nothing stands
    buildings = building_mask(canopy, classes)
    assert buildings[142:153, 142:153].all()
    kwargs = {"bounds": bounds, "rng_seed": 3, "max_plants": 100}
    plants = plants_from_canopy(canopy, buildings, clear_zones=[], **kwargs)
    assert plants == plants_from_canopy(canopy, buildings, clear_zones=[], **kwargs)
    found = {
        (round(e + 99.5), round(99.5 - n)): (cls, h, radius) for e, n, cls, h, radius, _ in plants
    }
    assert set(found) == {(60, 50), (40, 120), (150, 30)}
    assert found[(60, 50)][:2] == (CLASS_SCATTERED_TREES, 9.0)
    assert found[(150, 30)][:2] == (CLASS_GARRIGUE_SCRUB, 1.5)
    assert 3.0 < found[(60, 50)][2] < 4.5

    zone = ClearZone(name="Launch", east_m=-39.5, north_m=49.5, radius_m=10.0)
    assert len(plants_from_canopy(canopy, buildings, clear_zones=[zone], **kwargs)) == 2
    capped = plants_from_canopy(canopy, buildings, clear_zones=[], **(kwargs | {"max_plants": 1}))
    assert [p[3] for p in capped] == [9.0]

    refined = refine_classes_with_canopy(classes, canopy, buildings, [zone], bounds)
    assert not (refined == CLASS_DENSE_FOREST).any()
    assert refined[120, 40] == CLASS_SCATTERED_TREES and refined[50, 60] == CLASS_OPEN_GRASS
    assert refined[147, 147] == CLASS_ROAD_BUILT_UP


def test_ortho_sources_manifest_valid() -> None:
    """Verify committed IGN BD ORTHO 20 cm manifest records all 49 tiles with SHA-256."""
    assert DEFAULT_ORTHO_SOURCES_MANIFEST.exists()
    manifest = json.loads(DEFAULT_ORTHO_SOURCES_MANIFEST.read_text(encoding="utf-8"))
    assert manifest["schema_version"] == 0
    assert manifest["crs"] == "EPSG:2154"
    assert manifest["layer"] == IGN_ORTHO_LAYER
    assert manifest["resolution_m"] == 0.2
    assert "Licence Ouverte" in manifest["licence"]

    expected_names = {s.name for s in default_ortho_tile_specs()}
    files = manifest["files"]
    assert len(files) == 49
    assert {f["name"] for f in files} == expected_names
    for entry in files:
        assert len(entry["sha256"]) == 64
        assert entry["size_bytes"] > 0
        assert entry["width_px"] == 4000
        assert entry["height_px"] == 4000


def test_ue_height_encoding_roundtrip_subcentimetre() -> None:
    """Verify UE ZScale=100.0 16-bit height encoding has <= 0.4 cm quantization error."""
    zs = np.linspace(0.0, 500.0, 1001)
    encoded = encode_ue_height_u16(zs)
    assert encoded.dtype == np.uint16
    decoded = decode_ue_height_m(encoded)
    max_err_m = float(np.max(np.abs(decoded - zs)))
    assert max_err_m <= 0.5 / 128.0 + 1e-12  # <= 0.390625 cm


def test_vectorized_terrain_sampling_matches_scalar_exact() -> None:
    """Verify vectorized NW-SE diagonal sampler matches TerrainProvider.sample exactly."""
    terrain = TerrainProvider.from_site_dir(DEFAULT_SYNTHETIC_SITE_DIR, verify_checksums=True)
    xs = np.linspace(terrain.x_min, terrain.x_max, 25)
    ys = np.linspace(terrain.y_max, terrain.y_min, 25)
    grid = sample_terrain_grid_vectorized(terrain, xs, ys)
    assert grid.shape == (25, 25)
    for r, y in enumerate(ys):
        for c, x in enumerate(xs):
            ref = terrain.sample(float(x), float(y)).height_m
            assert abs(float(grid[r, c]) - ref) < 1e-12


def test_ue_terrain_and_ortho_export_offline(tmp_path: Path) -> None:
    """Offline test of UE Landscape heightmap + synthetic EPSG:2154 ortho resampling & parity."""
    site_dir = tmp_path / "site"
    generate_synthetic_romaniere_site(site_dir)
    terrain = TerrainProvider.from_site_dir(site_dir, verify_checksums=True)

    # Create a single synthetic EPSG:2154 RGB JPEG covering the full site in L93
    corners = [
        terrain.frame.local_to_lambert93(cx, cy, 0.0)
        for cx in (terrain.x_min, terrain.x_max)
        for cy in (terrain.y_min, terrain.y_max)
    ]
    e0 = math.floor(min(c[0] for c in corners) / 100.0) * 100.0 - 200.0
    n0 = math.floor(min(c[1] for c in corners) / 100.0) * 100.0 - 200.0
    span_m = 6400.0
    res_m = 20.0
    px = int(round(span_m / res_m))  # 320x320

    ortho_dir = tmp_path / "ign_bd_ortho"
    ortho_dir.mkdir()
    rng = np.random.default_rng(42)
    rgb = np.zeros((px, px, 3), dtype=np.uint8)
    rgb[:, :, 0] = 60 + rng.integers(0, 40, size=(px, px), dtype=np.uint8)
    rgb[:, :, 1] = 100 + rng.integers(0, 50, size=(px, px), dtype=np.uint8)
    rgb[:, :, 2] = 55 + rng.integers(0, 30, size=(px, px), dtype=np.uint8)
    tile_file = ortho_dir / "synthetic_ortho.jpg"
    Image.fromarray(rgb, mode="RGB").save(tile_file, format="JPEG", quality=95)

    ortho_manifest_path = tmp_path / "ortho_sources.json"
    ortho_manifest = {
        "schema_version": 0,
        "crs": "EPSG:2154",
        "resolution_m": res_m,
        "licence": "Licence Ouverte v2.0 (synthetic test)",
        "attribution": "Test Ortho",
        "files": [
            {
                "name": tile_file.name,
                "tx": 0,
                "ty": 0,
                "bbox_epsg2154": [e0, n0, e0 + span_m, n0 + span_m],
                "width_px": px,
                "height_px": px,
                "resolution_m": res_m,
                "size_bytes": tile_file.stat().st_size,
                "sha256": sha256_file(tile_file),
            }
        ],
    }
    ortho_manifest_path.write_text(json.dumps(ortho_manifest), encoding="utf-8")

    # Export UE Landscape heightmap (253x253 valid UE spec) + 2x2 ortho tiles + 256x256 overview
    spec = UeLandscapeSpec(
        components_x=4, components_y=4, sections_per_component=1, quads_per_section=63
    )
    assert spec.width_px == 253
    rep = export_ue_terrain_and_ortho(
        site_dir=site_dir,
        ortho_data_dir=ortho_dir,
        ortho_sources_manifest=ortho_manifest_path,
        landscape_spec=spec,
        overview_size_px=256,
        ortho_tile_grid=2,
        ortho_tile_resolution_m=20.0,
    )

    assert rep.heightmap_path.exists()
    assert rep.meta_path.exists()
    assert rep.ortho_overview_path is not None and rep.ortho_overview_path.exists()
    assert rep.num_ortho_tiles == 4

    # Sub-centimetre vertex parity against libwindsim HeightmapTerrain
    assert rep.parity.vertex_max_abs_err_m <= 0.005
    assert rep.parity.vertex_rmse_m <= 0.003

    with Image.open(rep.heightmap_path) as hm:
        arr = np.asarray(hm)
        assert arr.dtype == np.uint16
        assert arr.shape == (253, 253)

    meta = json.loads(rep.meta_path.read_text(encoding="utf-8"))
    assert meta["schema_version"] == 0
    assert meta["width_px"] == 253 and meta["height_px"] == 253
    assert meta["ue_transform"]["location_cm"][2] == UE_Z_ORIGIN_CM
    assert meta["ue_transform"]["scale_cm"][2] == UE_Z_SCALE_CM
    assert meta["heightmap_sha256"] == sha256_file(rep.heightmap_path)
    assert meta["ortho"]["overview_sha256"] == sha256_file(rep.ortho_overview_path)
    assert len(meta["ortho"]["tiles"]) == 4


def test_landcover_classifier_cliffs_forest_roads_and_clear_zones() -> None:
    """Verify spectral + slope classification distinguishes cliffs, forest, roads, and clear zones."""
    n = 200
    cell_m = 5.0
    rng = np.random.default_rng(7)

    # Base: bright smooth open grass meadow
    ortho = np.zeros((n, n, 3), dtype=np.uint8)
    ortho[:, :, 0] = 135
    ortho[:, :, 1] = 160
    ortho[:, :, 2] = 95
    elev = np.full((n, n), 120.0, dtype=np.float32)

    # Region 1 (top band rows 10..40): steep limestone cliff (slope ~ 55 deg)
    for r in range(10, 41):
        elev[r, :] = 120.0 + (41 - r) * (cell_m * 1.45)
    ortho[10:41, :, :] = [190, 185, 175]

    # Region 2 (rows 70..130, cols 20..90): dark textured Mediterranean pine forest
    forest_noise = rng.integers(-28, 29, size=(60, 70))
    ortho[70:130, 20:90, 0] = np.clip(38 + forest_noise, 8, 90).astype(np.uint8)
    ortho[70:130, 20:90, 1] = np.clip(58 + forest_noise, 12, 110).astype(np.uint8)
    ortho[70:130, 20:90, 2] = np.clip(32 + forest_noise, 8, 80).astype(np.uint8)

    # Region 3 (rows 150..170, cols 110..170): pale flat asphalt road / built-up
    ortho[150:170, 110:170, :] = [180, 178, 176]

    # Clear zone right inside the forest patch center (should be forced to open grass!)
    cz = ClearZone(name="Launch 1875", east_m=-225.0, north_m=0.0, radius_m=50.0)
    classes = classify_landcover_from_ortho_and_dem(
        ortho,
        elev,
        cell_m,
        x_min=-500.0,
        x_max=500.0,
        y_min=-500.0,
        y_max=500.0,
        clear_zones=[cz],
    )

    # Steep cliff band must be bare rock cliff
    assert np.mean(classes[14:37, 50:150] == CLASS_BARE_ROCK_CLIFF) > 0.95
    # Forest region outside clear zone must be dense forest
    assert np.mean(classes[75:90, 25:85] == CLASS_DENSE_FOREST) > 0.85
    # Flat pale asphalt must be road/built-up
    assert np.mean(classes[152:168, 112:168] == CLASS_ROAD_BUILT_UP) > 0.95
    # Clear zone center (row 100, col 55 -> east=-225, north=0) must have NO vegetation
    assert classes[100, 55] == CLASS_OPEN_GRASS


def test_vegetation_pipeline_deterministic_and_clear_zones_enforced(tmp_path: Path) -> None:
    """End-to-end offline vegetation pipeline: determinism, height parity, clear zones, CSV & plot."""
    site_dir = tmp_path / "site"
    generate_synthetic_romaniere_site(site_dir)
    terrain = TerrainProvider.from_site_dir(site_dir, verify_checksums=True)

    # Build a synthetic textured forest+meadow ortho_overview.png aligned to site bounds
    ov_dir = site_dir / "terrain"
    ov_dir.mkdir(exist_ok=True)
    ov_path = ov_dir / "ortho_overview.png"
    rng = np.random.default_rng(123)
    h = w = 256
    noise = rng.integers(-25, 26, size=(h, w))
    # Dark textured green forest everywhere (including over launch/landing to test clear zones!)
    rgb = np.zeros((h, w, 3), dtype=np.uint8)
    rgb[:, :, 0] = np.clip(48 + noise, 10, 110).astype(np.uint8)
    rgb[:, :, 1] = np.clip(72 + noise, 15, 130).astype(np.uint8)
    rgb[:, :, 2] = np.clip(40 + noise, 10, 100).astype(np.uint8)
    Image.fromarray(rgb, mode="RGB").save(ov_path, format="PNG")

    plot_path = tmp_path / "plot.png"
    rep1 = generate_site_vegetation(
        site_dir=site_dir,
        ortho_overview_path=ov_path,
        grid_size_px=256,
        rng_seed=999,
        max_instances=5000,
        plot_png_path=plot_path,
    )
    csv_bytes_1 = rep1.instances_csv_path.read_bytes()
    png_bytes_1 = rep1.landcover_png_path.read_bytes()

    # Determinism check: identical output on second run
    rep2 = generate_site_vegetation(
        site_dir=site_dir,
        ortho_overview_path=ov_path,
        grid_size_px=256,
        rng_seed=999,
        max_instances=5000,
        plot_png_path=None,
    )
    assert rep2.instances_csv_path.read_bytes() == csv_bytes_1
    assert rep2.landcover_png_path.read_bytes() == png_bytes_1

    assert rep1.total_instances > 100
    assert plot_path.exists() and plot_path.stat().st_size > 5000

    # Verify UTF-8, LF-only, invariant decimal format, header, height parity, and clear zones
    assert b"\r\n" not in csv_bytes_1
    lines = csv_bytes_1.decode("utf-8").splitlines()
    assert lines[0] == "east_m,north_m,up_m,class_id,height_m,crown_radius_m,yaw_deg"

    meta = json.loads(rep1.meta_json_path.read_text(encoding="utf-8"))
    clear_zones = meta["clear_zones"]
    assert len(clear_zones) == 2  # Launch 1875 + Landing 1876

    for line in lines[1:200]:
        parts = line.split(",")
        assert len(parts) == 7
        e, n, u = float(parts[0]), float(parts[1]), float(parts[2])
        cid = int(parts[3])
        assert cid >= CLASS_GARRIGUE_SCRUB
        # Height matches TerrainProvider
        assert abs(u - terrain.sample(e, n).height_m) < 0.002
        # Clear zones strictly respected
        for cz in clear_zones:
            dist = math.hypot(e - cz["east_m"], n - cz["north_m"])
            assert dist >= cz["radius_m"] - 1e-6
