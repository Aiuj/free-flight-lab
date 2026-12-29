"""The package for a machine without the repository (P4-B4)."""

from __future__ import annotations

import json
import re
from pathlib import Path

import pytest

from tools.release import stage as release

REPO_ROOT = Path(__file__).resolve().parents[1]
SITE = "somewhere"
CLI = next((REPO_ROOT / "build" / "win-dev").rglob("windsim-cli.exe"), None)


def put(path: Path, value: object = "x") -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(value if isinstance(value, str) else json.dumps(value), encoding="utf-8")


@pytest.fixture
def repo(tmp_path: Path) -> Path:
    """A small repository with one site, and an empty packaged game beside it."""
    root = tmp_path / "repo"
    site = root / "sites" / SITE
    for name in (*release.REQUIRED, *release.REQUIRED_FAR, "terrain/lake.json", "terrain/a.r16"):
        put(site / name)
    put(site / "terrain/ortho_tiles/big.png")
    put(site / "wind/a.wsgrid")
    put(site / "wind/a.wsgrid.json", {})
    put(site / "wind/library.json", {"cases": [{"wsgrid": "wind/a.wsgrid"}]})
    source = {"dataset": "IGN LiDAR HD", "acquired": "2026-12-22T19:14:08Z", "licence": "LO 2.0"}
    terrain = {"tiles": [{"file": "terrain/a.r16"}], "sources": [source]}
    put(site / "manifest.json", {"layers": {"terrain": terrain}})
    put(root / f"scenarios/{SITE}-p1.json", {"site": {"manifest": f"sites/{SITE}/manifest.json"}})
    put(root / f"scenarios/{SITE}-test.json", {"site": {"manifest": "tests/x/manifest.json"}})
    put(root / "scenarios/elsewhere-p1.json", {})
    folder = "equipment/paragliding"
    gliders = [{"id": name, "file": f"{folder}/{name}.json"} for name in ("niviuk-x", release.WING)]
    put(root / folder / "catalog.json", {"gliders": gliders, "harnesses": []})
    for glider in gliders:
        put(root / glider["file"], glider)
    put(root / "LICENSE")
    put(root / "LICENSE-DATA")
    put(tmp_path / "game/FreeFlightLab.exe")
    return root


def run(repo: Path) -> dict:
    return release.stage(repo.parent / "game", repo, (SITE,))


def test_the_package_holds_what_the_game_reads_and_no_more(repo: Path) -> None:
    index = run(repo)
    files = set(index["files"])
    assert f"sites/{SITE}/wind/a.wsgrid" in files
    assert f"sites/{SITE}/terrain/a.r16" in files
    assert f"scenarios/{SITE}-p1.json" in files
    assert set(release.NOTICES) <= files
    launcher = (repo.parent / "game/LANCER-EN-VR.bat").read_text("utf-8")
    assert "FreeFlightLab.exe" in launcher and "-vr" in launcher.split()
    for name in files:
        assert "ortho_tiles" not in name and "elsewhere" not in name and "-test" not in name
    catalog = json.loads(
        (repo.parent / "game/equipment/paragliding/catalog.json").read_text(encoding="utf-8")
    )
    assert [g["id"] for g in catalog["gliders"]] == [release.WING]
    assert catalog["default_glider_id"] == release.WING
    assert "IGN LiDAR HD, 2026-12-22" in (repo.parent / "game/ATTRIBUTIONS.txt").read_text("utf-8")


def test_a_second_run_leaves_no_old_file(repo: Path) -> None:
    run(repo)
    (repo / f"scenarios/{SITE}-p1.json").rename(repo / f"scenarios/{SITE}-p2.json")
    assert f"scenarios/{SITE}-p2.json" in run(repo)["files"]
    assert not (repo.parent / f"game/scenarios/{SITE}-p1.json").exists()


def test_folders_of_someone_else_are_kept(repo: Path) -> None:
    put(repo.parent / "game/sites/mine.txt")
    with pytest.raises(FileExistsError):
        run(repo)
    assert (repo.parent / "game/sites/mine.txt").exists()


@pytest.mark.parametrize("name", ["wind/a.wsgrid", "wind/a.wsgrid.json", "terrain/a.r16"])
def test_a_missing_file_stops_the_package(repo: Path, name: str) -> None:
    (repo / "sites" / SITE / name).unlink()
    with pytest.raises(FileNotFoundError, match=re.escape(name)):
        run(repo)


@pytest.mark.parametrize("text", ["Hiko", "{root}", "D:\\\\windsim\\\\private\\\\tracks"])
def test_what_must_stay_here_stops_the_package(repo: Path, text: str) -> None:
    put(repo / "sites" / SITE / "sports/paragliding/routes.json", text.format(root=repo))
    with pytest.raises(ValueError, match=r"routes\.json"):
        run(repo)


@pytest.mark.skipif(CLI is None, reason="needs scripts/build.ps1 -Preset win-dev")
def test_a_scenario_that_does_not_open_is_found(tmp_path: Path) -> None:
    source = json.loads((REPO_ROOT / "scenarios/drift-point-uniform.json").read_text("utf-8"))
    put(tmp_path / "scenarios/good.json", source)
    put(tmp_path / "scenarios/bad.json", source | {"wind": {"type": "wsgrid", "wsgrid": "no.x"}})
    failed = release.unopened(tmp_path, CLI)
    assert len(failed) == 1 and failed[0].startswith("bad.json")


def test_a_flight_track_is_refused(tmp_path: Path) -> None:
    put(tmp_path / "a.igc")
    assert release.audit(tmp_path, [tmp_path / "a.igc"], ()) == ["a.igc: flight track"]


def test_the_generic_wing_flies_like_the_reference_wing() -> None:
    folder = REPO_ROOT / "equipment/paragliding"
    generic, reference = (
        json.loads((folder / f"{name}.json").read_text(encoding="utf-8"))
        for name in (release.WING, "light-en-b-24")
    )
    assert not release.is_commercial(generic)
    for block in ("geometry", "mass", "lines", "controls_dynamics", "aerodynamics_p0_estimate"):
        for value in (generic[block], reference[block]):
            value.pop("source", None)
            value.pop("estimate", None)
        assert generic[block] == reference[block]


@pytest.mark.parametrize("prior", [False, True])
def test_foreign_content_is_preserved(repo: Path, prior: bool) -> None:
    game = repo.parent / "game"
    if prior:
        run(repo)
    else:
        put(game / "package.json", {"name": "another project"})
    before = (game / "package.json").read_bytes()
    put(game / "sites/mine.txt")
    with pytest.raises(FileExistsError):
        run(repo)
    assert (game / "sites/mine.txt").read_text() == "x"
    assert (game / "package.json").read_bytes() == before


@pytest.mark.parametrize(
    "name",
    ["WindSim/traces/trace-test.jsonl", "Logs/WindSimUE.log", "WindSim/feedback/feedback.json"],
)
def test_used_package_is_refused(repo: Path, name: str) -> None:
    run(repo)
    saved = repo.parent / "game/WindSimUE/Saved" / name
    put(saved)
    with pytest.raises(FileExistsError, match="Saved"):
        run(repo)
    assert saved.read_text() == "x"


@pytest.mark.skipif(CLI is None, reason="needs scripts/build.ps1 -Preset win-dev")
def test_only_validated_scenarios_are_published(repo: Path) -> None:
    game = repo.parent / "game"
    run(repo)
    with pytest.raises(ValueError, match="somewhere-p1.json"):
        release.stage(game, repo, (SITE,), cli=CLI)
    assert not json.loads((game / "package.json").read_text())["complete"]
    put(
        repo / "scenarios/somewhere-p1.json",
        (REPO_ROOT / "scenarios/drift-point-uniform.json").read_text(),
    )
    assert release.stage(game, repo, (SITE,), cli=CLI)["complete"]


def test_prepare_archive_and_preserve_changes(repo: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    game = repo.parent / "game"
    run(repo)
    monkeypatch.setattr("sys.argv", ["stage", "--package", str(game), "--prepare-archive"])
    release.main()
    assert not json.loads((game / "package.json").read_text())["complete"]
    assert run(repo)["complete"]
    changed = game / "sites/somewhere/manifest.json"
    put(changed, "mine")
    with pytest.raises(FileExistsError):
        release.main()
    assert changed.read_text() == "mine"


def test_failed_audit_preserves_previous_data(repo: Path) -> None:
    run(repo)
    name = "sites/somewhere/sports/paragliding/routes.json"
    put(repo / name, "Hiko")
    with pytest.raises(ValueError):
        run(repo)
    assert (repo.parent / "game" / name).read_text() == "x"


def test_a_site_without_computed_wind_is_complete_only_when_listed(repo: Path) -> None:
    site = repo / "sites" / SITE
    (site / "wind/library.json").unlink()
    with pytest.raises(FileNotFoundError, match="library"):
        release.site_files(site)
    listed = repo / "sites" / release.WITHOUT_WIND[0]
    site.rename(listed)
    assert "wind/library.json" not in release.site_files(listed)
