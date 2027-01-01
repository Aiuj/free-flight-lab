"""Saint-Andre-les-Alpes (Le Chalvet) and Saint-Vincent-les-Forts / Dormillouse sites (P4-B22)."""

from __future__ import annotations

import json
import math
from pathlib import Path

import pytest

from tools.igc.batch import REPO_ROOT
from tools.site_pipeline.site_def import HALF_EXTENT_M, load_site

SERRE_PONCON_SITES = {
    "saint-vincent-les-forts": {"Saint-Vincent", "La Tyre"},
    "dormillouse-montclar": {"La Chau", "Dormillouse", "Col Saint-Jean"},
}
CHALVET_PLACES = {"Chalvet Sud", "Chalvet Ouest", "Chalvet Est", "Les Iscles", "Moriez"}
ALL_NEW_SITES = ("saint-andre-chalvet", "saint-vincent-les-forts", "dormillouse-montclar")
BASE_SCENARIOS = (
    "p1-ridge p1-uniform p2-launch-to-landing p2-practice p2-soaring p3-calm-morning p3-high "
    "p3-spring-thermal p3-strong-ridge"
).split()


def _places(site) -> dict[str, tuple[float, float]]:
    return {
        p["short_name"]: site.frame.wgs84_to_local(p["lat_deg"], p["lon_deg"])[:2]
        for p in (site.launch, *site.launches, site.landing, *site.landings)
    }


def test_chalvet_places_fit_in_the_detailed_square() -> None:
    site = load_site("saint-andre-chalvet")
    places = _places(site)
    assert set(places) == CHALVET_PLACES
    for name in CHALVET_PLACES:
        assert max(map(abs, places[name])) < HALF_EXTENT_M - 200.0, name
    assert site.vegetation == "haute-provence"
    assert site.far is not None and site.far.lake == "Lac de Castillon"


@pytest.mark.parametrize("site_id", SERRE_PONCON_SITES)
def test_serre_poncon_local_places_share_the_detailed_square(site_id: str) -> None:
    site = load_site(site_id)
    places = _places(site)
    assert set().union(*SERRE_PONCON_SITES.values()) == set(places)
    for name in SERRE_PONCON_SITES[site_id]:
        assert max(map(abs, places[name])) < HALF_EXTENT_M - 200.0, name
    assert site.vegetation == "alpine"
    assert site.far is not None and site.far.lake == "Lac de Serre-Ponçon"


def test_serre_poncon_is_one_place_in_the_menu() -> None:
    places = [load_site(site).place for site in SERRE_PONCON_SITES]
    assert all(p is not None for p in places)
    assert {p["id"] for p in places} == {"serre-poncon"}
    assert {p["name"] for p in places} == {"Saint-Vincent - Dormillouse"}
    assert [bool(p["main"]) for p in places] == [True, False]


@pytest.mark.parametrize("site_id", ALL_NEW_SITES)
def test_new_site_scenarios_start_at_the_main_launch(site_id: str) -> None:
    site = load_site(site_id)
    for name in (*BASE_SCENARIOS, "p4-lake-breeze", "p4-wind-library"):
        path = REPO_ROOT / "scenarios" / f"{site_id}-{name}.json"
        assert path.is_file(), path.name
        data = json.loads(path.read_text(encoding="utf-8"))
        assert data["id"] == path.stem
        assert data["site"] == {"id": site_id, "manifest": f"sites/{site_id}/manifest.json"}
        east, north, up = data["initial_state"]["position_m"]
        assert math.dist((east, north), site.launch_xy) < 60.0
        if data["start_mode"] == "ground_launch":
            assert up == pytest.approx(_ground(site_id, east, north, up), abs=1.0)


def _ground(site_id: str, east: float, north: float, default: float) -> float:
    folder: Path = REPO_ROOT / "sites" / site_id
    if not (folder / "manifest.json").is_file():
        return default
    from tools.site_pipeline.terrain import TerrainProvider

    return TerrainProvider.from_site_dir(folder).height(east, north)
