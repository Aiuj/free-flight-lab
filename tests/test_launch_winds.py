"""Every launch runs down its slope and into a wind of its published sector (P4-A14)."""

from __future__ import annotations

import json

import pytest

from tools.igc.batch import REPO_ROOT
from tools.site_pipeline.places import (
    MAX_CROSSWIND_DEG,
    angle_between,
    in_sector,
    launch_problems,
)
from tools.site_pipeline.site_def import load_site
from tools.site_pipeline.terrain import TerrainProvider

FAR_SITES = (
    "annecy-planfait",
    "moustiers-verdon",
    "aiguines-verdon",
    "saint-andre-chalvet",
    "saint-vincent-les-forts",
    "dormillouse-montclar",
)


def test_angles_and_sectors_go_through_north() -> None:
    assert angle_between(350.0, 10.0) == pytest.approx(20.0)
    assert in_sector(5.0, [337.5, 22.5]) and in_sector(337.5, [337.5, 22.5])
    assert not in_sector(180.0, [337.5, 22.5])


@pytest.mark.parametrize("site_id", FAR_SITES)
def test_wind_is_ahead_and_in_the_published_sector(site_id: str) -> None:
    site = load_site(site_id)
    for p in (site.launch, *site.launches):
        assert angle_between(p["heading_deg"], p["wind_from_deg"]) <= MAX_CROSSWIND_DEG, p["name"]
        assert in_sector(p["wind_from_deg"], p["wind_sector_deg"]), p["name"]


@pytest.mark.parametrize("site_id", FAR_SITES)
def test_scenarios_blow_onto_the_main_launch(site_id: str) -> None:
    wind = load_site(site_id).wind_from_deg
    files = sorted((REPO_ROOT / "scenarios").glob(f"{site_id}-*.json"))
    # Nine generated for every site, and the ones of P4-B1 where the site has them.
    assert len([p for p in files if "-p4-" not in p.name]) == 9
    for path in files:
        data = json.loads(path.read_text(encoding="utf-8"))
        assert data["initial_state"]["heading_deg"] == wind, path.name
        assert data["wind"].get("from_deg", wind) == wind, path.name


@pytest.mark.parametrize("site_id", FAR_SITES)
def test_launches_run_down_the_measured_slope(site_id: str) -> None:
    folder = REPO_ROOT / "sites" / site_id
    if not (folder / "terrain" / "far_meta.json").is_file():
        pytest.skip("needs the built site")
    terrain = TerrainProvider.from_site_dir(folder, verify_checksums=False)
    assert launch_problems(load_site(site_id), terrain) == []
