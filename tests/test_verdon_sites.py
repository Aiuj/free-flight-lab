"""Moustiers and Aiguines: a detailed square around several places, and the plants of the Verdon (P4-A9)."""

from __future__ import annotations

import json
import math
from pathlib import Path

import numpy as np
import pytest

from tools.igc.batch import REPO_ROOT
from tools.routes.propose import propose_from_terrain, slope_points
from tools.routes.rating import RouteChecker, Wind
from tools.site_pipeline import far
from tools.site_pipeline.site_def import HALF_EXTENT_M, load_site
from tools.thermals.build import MAIN_COUNT, site_sources
from tools.thermals.grid import HeightGrid
from tools.thermals.potential import potential_map

SITES = {
    "moustiers-verdon": {"Montdenier", "Courchon", "Reine Jeanne", "Vincel"},
    "aiguines-verdon": {"Le Puits", "Les Vernis", "Galetas"},
}
SCENARIOS = (
    "p1-ridge p1-uniform p2-launch-to-landing p2-practice p2-soaring p3-calm-morning p3-high "
    "p3-spring-thermal p3-strong-ridge"
).split()


def _places(site) -> dict[str, tuple[float, float]]:
    return {
        p["short_name"]: site.frame.wgs84_to_local(p["lat_deg"], p["lon_deg"])[:2]
        for p in (site.launch, *site.launches, site.landing, *site.landings)
    }


@pytest.mark.parametrize("site_id", SITES)
def test_local_places_share_the_detailed_square(site_id: str) -> None:
    site = load_site(site_id)
    places = _places(site)
    assert set().union(*SITES.values()) == set(places)  # Each site can fly to the other one
    for name in SITES[site_id]:
        assert max(map(abs, places[name])) < HALF_EXTENT_M - 200.0, name


def test_the_frame_is_centred_on_the_centre_or_the_launch() -> None:
    moustiers = load_site("moustiers-verdon")
    centre = moustiers.centre
    assert moustiers.frame.wgs84_to_local(centre["lat_deg"], centre["lon_deg"])[
        :2
    ] == pytest.approx((0.0, 0.0), abs=0.01)
    assert math.hypot(*moustiers.launch_xy) > 1000.0
    assert load_site("annecy-planfait").launch_xy == pytest.approx((0.0, 0.0), abs=0.01)


def _hill(east: float) -> HeightGrid:
    """A west face from 450 m to 1050 m, with its middle at `east`."""
    axis = np.arange(-4000.0, 4001.0, 40.0)
    xx, yy = np.meshgrid(axis, axis)
    top = 600.0 + 30.0 * np.cos(yy / 300.0)
    return HeightGrid(-4000.0, -4000.0, 40.0, 450.0 + top / (1.0 + np.exp(-(xx - east) / 120.0)))


def test_routes_and_main_thermals_start_from_a_launch_away_from_the_origin() -> None:
    launch = (1100.0, 300.0)
    hill = _hill(1000.0)
    pot = potential_map(hill, np.full(hill.z.shape, 0.7), 43.8)
    sources = site_sources([], pot, launch=launch)
    main = [s for s in sources if s["main"]]
    assert len(main) == MAIN_COUNT
    reach = [math.dist((s["east_m"], s["north_m"]), launch) for s in main]
    assert max(reach) < 1800.0

    checker = RouteChecker(hill, sources, (0.0, 0.0), Wind(270.0, 2.5), (), launch)
    slope = slope_points(checker)
    assert slope and all(math.dist(p, launch) < 700.0 for p in slope)
    routes = propose_from_terrain(checker)
    assert routes
    for route in routes:
        start = route["turnpoints"][0]
        assert (start["east_m"], start["north_m"]) == launch


def test_mixed_stands_of_the_verdon_keep_their_leading_side() -> None:
    codes = ("FF1G01-01", "FF31", "FF32", "FF2-52-52", "LA4")
    kind = np.array([far.stand_kind(c, "haute-provence") for c in codes])
    share = far.conifer_share(kind, np.full(5, 900.0), "haute-provence")
    assert share[0] < 0.1 < share[1] < 0.5 < share[2] < 0.9 < share[3]
    assert 0.3 < share[4] < 0.6  # Pines spread over the heaths
    for code in codes:
        assert far.stand_kind(code, "alpine") == far.forest_kind(code)


@pytest.mark.parametrize("site_id", SITES)
def test_scenarios_start_at_the_main_launch(site_id: str) -> None:
    site = load_site(site_id)
    for name in SCENARIOS:
        path = REPO_ROOT / "scenarios" / f"{site_id}-{name}.json"
        data = json.loads(path.read_text(encoding="utf-8"))
        assert data["id"] == path.stem
        assert data["site"] == {"id": site_id, "manifest": f"sites/{site_id}/manifest.json"}
        east, north, up = data["initial_state"]["position_m"]
        assert math.dist((east, north), site.launch_xy) < 60.0
        if data["start_mode"] == "ground_launch":
            assert up == pytest.approx(_ground(site_id, east, north, up), abs=1.0)


def _ground(site_id: str, east: float, north: float, default: float) -> float:
    """Height of the built site, which is not in the repository."""
    folder: Path = REPO_ROOT / "sites" / site_id
    if not (folder / "manifest.json").is_file():
        return default
    from tools.site_pipeline.terrain import TerrainProvider

    return TerrainProvider.from_site_dir(folder).height(east, north)


def test_the_crest_launch_is_the_main_one_of_aiguines() -> None:
    site = load_site("aiguines-verdon")
    assert site.launch["short_name"] == "Les Vernis"  # P4-A15: from it the gorge is in sight


def test_backwater_is_the_part_of_the_river_at_the_lake_level() -> None:
    river = np.array([[1, 1, 1, 0]], dtype=np.uint8)
    ground = np.array([[475.3, 475.9, 476.2, 470.0]])
    assert far.backwater(river, ground, 475.5).tolist() == [[True, True, False, False]]


def test_pitches_stay_inside_on_gentle_ground_and_off_the_trunks() -> None:
    trunks = np.array([[20.0, 20.0], [60.0, 40.0]])

    def inside(e: float, _n: float) -> bool:
        return e < 100.0

    def height(e: float, n: float) -> float:
        return 480.0 + (0.5 * (n - 100.0) if n > 100.0 else 0.0)  # Steep in the north

    box = (0.0, 200.0, 0.0, 200.0)
    pitches = far.camp_pitches(inside, height, trunks, box)
    assert len(pitches) > 20
    assert pitches == far.camp_pitches(inside, height, trunks, box)
    for east, north, up, _, kind in pitches:
        assert east < 100.0 and north < 105.0 and up == pytest.approx(480.0, abs=0.1)
        assert np.hypot(*(trunks - (east, north)).T).min() >= far.CAMP_TRUNK_GAP_M - 0.01
        assert kind in (0, 1, 2)


@pytest.mark.parametrize("site_id", SITES)
def test_the_lake_enters_the_gorge_under_the_bridge(site_id: str) -> None:
    folder = REPO_ROOT / "sites" / site_id / "terrain"
    if not (folder / "landmarks.json").is_file():
        pytest.skip("needs the built site")
    frame = load_site(site_id).frame
    lake = json.loads((folder / "lake.json").read_text(encoding="utf-8"))
    squares = np.array(lake["squares_east_north_size_m"])

    def wet(lat: float, lon: float) -> bool:
        e, n, _ = frame.wgs84_to_local(lat, lon)
        x, y, s = squares.T
        return bool(((x <= e) & (e < x + s) & (y <= n) & (n < y + s)).any())

    marks = json.loads((folder / "landmarks.json").read_text(encoding="utf-8"))
    (bridge,) = marks["bridges"]
    assert bridge["name"] == "Pont du Galetas"
    line = np.array(bridge["line"])
    assert (line[:, 2] > lake["surface_m"] + 10.0).all()
    (camp,) = marks["campsites"]
    assert len(camp["pitches_east_north_up_yaw_kind"]) > 50
    galetas = _places(load_site(site_id))["Galetas"]
    middle = np.mean(np.array(camp["pitches_east_north_up_yaw_kind"])[:, :2], axis=0)
    assert math.dist(middle, galetas) < 400.0
    east, north = line[:, :2].mean(axis=0)
    lat, lon = frame.local_to_wgs84(east, north)[:2]
    assert wet(lat, lon)
    assert wet(43.79302, 6.2597)  # 1.2 km up the gorge


def test_the_two_levels_are_one_place_of_the_menu() -> None:
    places = [load_site(site).place for site in ("moustiers-verdon", "aiguines-verdon")]
    assert places[0]["id"] == places[1]["id"]
    assert places[0]["name"] == places[1]["name"]
    assert [place["main"] for place in places] == [True, False]
