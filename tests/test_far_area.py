"""The country around a site: far ground, lake, forest and its thermals and routes (P4)."""

from __future__ import annotations

import struct
from pathlib import Path

import numpy as np
import pytest

from tools.igc.batch import REPO_ROOT
from tools.routes.propose import curated_routes
from tools.routes.rating import RouteChecker, Wind
from tools.site_pipeline import far
from tools.site_pipeline.site_def import load_site
from tools.thermals.grid import HeightGrid
from tools.thermals.potential import known_sources, potential_map, terrain_sources

SITE_ID = "annecy-planfait"


def test_far_blocks_surround_the_detailed_square() -> None:
    site = load_site(SITE_ID)
    assert site.far.bounds == (-13000.0, 7800.0, -13000.0, 7800.0)
    assert load_site("romaniere-barres-rouges").far is None


def test_every_place_is_inside_and_named_once() -> None:
    site = load_site(SITE_ID)
    x0, x1, y0, y1 = site.far.bounds
    names = []
    for p in (site.launch, *site.launches, site.landing, *site.landings):
        e, n, _ = site.frame.wgs84_to_local(p["lat_deg"], p["lon_deg"])
        assert x0 < e < x1 and y0 < n < y1
        names.append(p.get("short_name", p["name"]))
    assert len(set(names)) == len(names)
    assert {"Planfait", "Perroix", "Doussard"} <= set(names)
    assert site.wind_from_deg == 260.0


def test_water_squares_cover_the_lake_exactly() -> None:
    rng = np.random.default_rng(3)
    mask = np.zeros((150, 210), dtype=bool)
    mask[20:140, 30:190] = True
    mask &= rng.random(mask.shape) > 0.02
    again = np.zeros(mask.shape, dtype=int)
    squares = far.water_squares(mask, -100.0, 500.0, 2.5)
    for east, north, size in squares:
        c, n = round((east + 100.0) / 2.5), round(size / 2.5)
        r = round((500.0 - north) / 2.5) - n
        again[r : r + n, c : c + n] += 1
    assert np.array_equal(again, mask.astype(int))  # No gap and no overlap
    assert len(squares) < mask.sum() / 3


def test_forest_file_keeps_every_plant(tmp_path: Path) -> None:
    rng = np.random.default_rng(5)
    count = 4000
    bounds = (-1300.0, 1300.0, -650.0, 1950.0)
    plants = np.column_stack(
        [
            rng.uniform(-1300, 1300, count),
            rng.uniform(-650, 1950, count),
            rng.uniform(440, 2350, count),
            rng.uniform(1, 40, count),
            rng.uniform(0.5, 7, count),
            rng.integers(0, 3, count),
            rng.uniform(0, 360, count),
        ]
    )
    far.write_forest(tmp_path / "forest.bin", bounds, plants, 650.0)
    raw = (tmp_path / "forest.bin").read_bytes()
    assert raw[:4] == b"WSFT"
    version, nx, ny, x0, y0, cell = struct.unpack_from("<IIIfff", raw, 4)
    assert (version, nx, ny, x0, y0, cell) == (1, 4, 4, -1300.0, -650.0, 650.0)
    index = np.frombuffer(raw, "<u4", nx * ny * 2, 28).reshape(-1, 2)
    records = np.frombuffer(raw, "<u2", offset=28 + index.nbytes).reshape(-1, 6)
    assert index[:, 1].sum() == records.shape[0] == count
    cells = np.repeat(np.arange(nx * ny), index[:, 1])
    east = x0 + (cells % nx + records[:, 0] / 65535) * cell
    north = y0 + (cells // nx + records[:, 1] / 65535) * cell
    back = np.sort(np.round(east, 1) * 1e5 + np.round(north, 1))
    assert back == pytest.approx(
        np.sort(np.round(plants[:, 0], 1) * 1e5 + np.round(plants[:, 1], 1)), abs=1.2e4
    )
    assert np.sort(records[:, 2] * 0.05) == pytest.approx(np.sort(plants[:, 2]), abs=0.03)


def test_conifers_follow_the_stand_and_the_altitude() -> None:
    assert far.forest_kind("FF1-09-09") != far.forest_kind("FF2-61-61")  # Beech, spruce or fir
    kinds = [far.forest_kind(c) for c in ("FF1-09-09", "FF31", "FF2-61-61")]
    share = far.conifer_share(np.array(kinds), np.full(3, 900.0))
    assert share[0] < 0.2 < share[1] < 0.8 < share[2]
    alone = far.conifer_share(np.full(2, far.forest_kind("LA4")), np.array([450.0, 1600.0]))
    assert alone[0] < 0.1 and alone[1] > 0.7


@pytest.fixture(scope="module")
def valley() -> HeightGrid:
    """A west face from a lake at 450 m up to 1650 m."""
    axis = np.arange(-8000.0, 8001.0, 80.0)
    xx, _ = np.meshgrid(axis, axis)
    return HeightGrid(-8000.0, -8000.0, 80.0, 450.0 + 1200.0 / (1.0 + np.exp(-xx / 500.0)))


def test_known_places_are_main_and_near_their_position(valley: HeightGrid) -> None:
    pot = potential_map(valley, np.full(valley.z.shape, 0.6), 45.85)
    places = [{"id": "wall", "east_m": 200.0, "north_m": 1000.0, "snap_m": 160.0}]
    (known,) = known_sources(pot, places, 2700.0)
    assert known["main"] and known["wind_sectors_deg"] == []
    assert np.hypot(known["east_m"] - 200.0, known["north_m"] - 1000.0) <= 160.0
    assert known["top_alt_m"] <= 2700.0
    for other in terrain_sources(pot, [known], 8, 1100.0, 2700.0):
        away = np.hypot(other["east_m"] - known["east_m"], other["north_m"] - known["north_m"])
        assert away > 1100.0


def test_second_landing_puts_a_route_in_reach(valley: HeightGrid) -> None:
    turn = {"kind": "turnpoint", "radius_m": 100.0, "ground_m": 450.0}
    route = {
        "id": "south",
        "turnpoints": [
            {"name": "L", "kind": "start", "east_m": 1000.0, "north_m": 5000.0, "radius_m": 100.0}
            | {"ground_m": float(valley.height(1000.0, 5000.0))},
            turn | {"name": "T", "east_m": -500.0, "north_m": -2500.0},
            turn | {"name": "G", "kind": "goal", "east_m": -900.0, "north_m": -4500.0},
        ],
    }
    wind, near_launch = Wind(290.0, 2.5), (-1500.0, 5000.0)
    alone = RouteChecker(valley, [], near_launch, wind).rate(route)
    both = RouteChecker(valley, [], near_launch, wind, [(-900.0, -4500.0)]).rate(route)
    assert len(both.problems) <= len(alone.problems)
    assert not alone.reachable


@pytest.mark.skipif(
    not (REPO_ROOT / "sites" / SITE_ID / "sports" / "paragliding" / "routes.json").is_file(),
    reason="needs the built site",
)
def test_both_lake_tours_are_reachable() -> None:
    from tools.routes.rating import load_checker

    site = load_site(SITE_ID)
    routes = curated_routes(
        site, load_checker(REPO_ROOT / "sites" / SITE_ID, Wind(site.wind_from_deg, 2.5))
    )
    assert [r["id"] for r in routes] == ["petit-tour-du-lac", "grand-tour-du-lac"]
    assert 18e3 < routes[0]["distance_m"] < 25e3 < 30e3 < routes[1]["distance_m"] < 40e3
