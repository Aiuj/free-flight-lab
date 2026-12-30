"""Each site apart from the base game (P4-B16, ADR-0036)."""

from __future__ import annotations

import json
import os
import subprocess
import zipfile
from pathlib import Path

import pytest
from test_release_stage import SITE, put, repo  # noqa: F401  (fixture)

from tools.release import installer, packs
from tools.release import stage as release

PACKED = "far-lake"
CHUNK = 101


@pytest.fixture
def two(repo: Path) -> Path:  # noqa: F811
    """The small repository with a second site, and the Unreal files of both."""
    for path in list((repo / "sites" / SITE).rglob("*")):
        if path.is_file():
            put(repo / "sites" / PACKED / path.relative_to(repo / "sites" / SITE), path.read_text())
    far = {"name": "Far lake", "region": "Alps", "lat_deg": 45.0, "lon_deg": 6.0}
    put(repo / "sites" / PACKED / "terrain/far_meta.json", far)
    put(
        repo / f"scenarios/{PACKED}-p1.json",
        {"site": {"manifest": f"sites/{PACKED}/manifest.json"}},
    )
    put(repo / "unreal/WindSimUE/Source/A.h", "UPROPERTY()\nfloat Speed = 1.0f;")
    unreal(repo)
    return repo


def unreal(root: Path) -> None:
    """What Unreal leaves in the package."""
    for chunk in (0, CHUNK):
        for kind in packs.CONTAINERS:
            put(
                root.parent / "game" / packs.PAKS / f"pakchunk{chunk}-Windows{kind}",
                f"{chunk}{kind}",
            )


def run(root: Path) -> dict:
    return release.stage(root.parent / "game", root, (SITE, PACKED), chunks={PACKED: CHUNK})


def files(folder: Path) -> set[str]:
    return {p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file()}


def test_a_site_leaves_nothing_in_the_base_game(two: Path) -> None:
    index = run(two)
    game, pack = two.parent / "game", two.parent / "packs" / PACKED
    assert index["sites"] == [SITE]
    assert not [n for n in files(game) if PACKED in n or f"pakchunk{CHUNK}" in n]
    assert not (game / "sites" / PACKED).exists()
    assert f"{packs.PAKS}/pakchunk0-Windows.ucas" in files(game)
    inside = files(pack)
    assert f"{packs.PAKS}/sites/{PACKED}/pakchunk{CHUNK}-Windows.ucas" in inside
    assert {f"scenarios/{PACKED}-p1.json", f"sites/{PACKED}/ATTRIBUTIONS.txt"} <= inside
    assert not inside & files(game)
    own = json.loads((pack / packs.index_name(PACKED)).read_text())
    assert own["compat"] == index["compat"] and own["chunk"] == CHUNK


def test_a_second_run_keeps_or_replaces_the_unreal_files(two: Path) -> None:
    run(two)
    before = files(two.parent / "packs")
    run(two)
    assert files(two.parent / "packs") == before
    unreal(two)
    run(two)
    assert files(two.parent / "packs") == before


def test_missing_unreal_files_stop_the_package(two: Path) -> None:
    part = two.parent / "game" / packs.PAKS / f"pakchunk{CHUNK}-Windows.utoc"
    part.unlink()
    with pytest.raises(FileNotFoundError, match="not complete"):
        run(two)
    for path in part.parent.glob(f"pakchunk{CHUNK}-*"):
        path.unlink()
    with pytest.raises(FileNotFoundError, match=PACKED):
        run(two)


def test_a_changed_pack_is_not_overwritten(two: Path) -> None:
    run(two)
    mine = two.parent / "packs" / PACKED / "notes.txt"
    put(mine, "mine")
    with pytest.raises(FileExistsError):
        run(two)
    assert mine.read_text() == "mine"


def test_old_unreal_files_go_before_a_new_package(two: Path) -> None:
    run(two)
    paks = two.parent / "game" / packs.PAKS
    put(paks / "WindSimUE-Windows.ucas")
    release.prepare(two.parent / "game")
    assert not packs.containers(paks)


def test_the_key_follows_what_a_cooked_level_depends_on(two: Path) -> None:
    header = two / "unreal/WindSimUE/Source/A.h"
    key = packs.compat(two, "5.8.4")
    put(header, "// A comment\nUPROPERTY()\n  float Speed = 1.0f;\nvoid NewFunction();")
    assert packs.compat(two, "5.8.4") == key
    assert packs.compat(two, "5.8.5") != key
    put(header, "UPROPERTY()\ndouble Speed = 1.0;")
    assert packs.compat(two, "5.8.4") != key


def test_the_register_covers_every_released_site() -> None:
    assert packs.register()["base"] == ["romaniere-barres-rouges"]
    for site in packs.chunks():
        assert (release.REPO_ROOT / "tools/site_pipeline/site_defs" / f"{site}.json").is_file()


def test_the_game_finds_each_site_at_a_fixed_address(
    two: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    base = run(two)
    monkeypatch.setattr(packs, "chunks", lambda: {PACKED: CHUNK})
    game, out = two.parent / "game", two.parent / "out"
    installer.check_packs(game, base)
    catalog = installer.write_packs(game, out, base["compat"])
    assert json.loads((out / packs.CATALOG).read_text("utf-8")) == catalog
    assert catalog["compat"] == base["compat"]
    row = catalog["sites"][0]
    assert row["meta"]["name"] == "Far lake"
    assert row["url"].startswith(
        f"https://github.com/Aiuj/free-flight-lab/releases/download/sites-{base['compat']}/"
    )
    archive = out / packs.tag(base["compat"]) / row["url"].rpartition("/")[2]
    assert archive.name == f"{PACKED}-{row['sha256'][:8]}.zip"
    assert (row["sha256"], row["size_bytes"]) == (release._digest(archive), archive.stat().st_size)
    with zipfile.ZipFile(archive) as content:
        assert content.testzip() is None
        assert set(content.namelist()) == files(two.parent / "packs" / PACKED)
    # Made again from the same content, on another day and commit: the same file, nothing to publish.
    index_path = two.parent / "packs" / PACKED / packs.index_name(PACKED)
    index = json.loads(index_path.read_text("utf-8"))
    release._write_json(index_path, index | {"build": "another"})
    for path in (two.parent / "packs").rglob("*"):
        os.utime(path, (1_000_000_000, 1_000_000_000))
    again = installer.write_packs(game, out, base["compat"])["sites"][0]
    assert (again["url"], again["sha256"]) == (row["url"], row["sha256"])
    assert [p.name for p in archive.parent.iterdir()] == [archive.name]
    release._write_json(index_path, index)
    with pytest.raises(ValueError, match="not made with"):
        installer.check_packs(game, base | {"compat": "other"})


HARNESS = """[Setup]
AppName=SitePacksHarness
AppVersion=1
CreateAppDir=no
Uninstallable=no
PrivilegesRequired=lowest
OutputDir={out}
OutputBaseFilename=harness

#include "{include}"

[Code]
function InitializeSetup: Boolean;
var
  App: String;
begin
  App := ExpandConstant('{{param:app}}');
  if ExpandConstant('{{param:remove|no}}') = 'yes' then
    RemoveSitePacks(App)
  else
    SaveStringToFile(ExpandConstant('{{param:list}}'), RemoveOldSites(App, 'a1'), False);
  Result := False;
end;
"""


def test_an_update_keeps_the_packs_it_can_open(tmp_path: Path) -> None:
    try:
        compiler = installer.find_compiler()
    except FileNotFoundError:
        pytest.skip("Inno Setup 6 is not installed")
    script = tmp_path / "harness.iss"
    include = installer.SCRIPT.with_name("site_packs.iss")
    script.write_text(HARNESS.format(out=tmp_path, include=include), encoding="utf-8-sig")
    subprocess.run([str(compiler), "/Qp", str(script)], check=True)

    app, listed = tmp_path / "Jeux d'été", tmp_path / "removed.txt"

    def harness(**values: object) -> None:
        line = [str(tmp_path / "harness.exe"), "/VERYSILENT", "/SUPPRESSMSGBOXES", f"/app={app}"]
        line += [f"/{name}={value}" for name, value in values.items()]
        assert subprocess.run(line, timeout=120).returncode == 1

    base = "romaniere-barres-rouges"
    for site in (base, "same", "older", "inside"):
        put(app / f"sites/{site}/manifest.json")
        put(app / f"scenarios/{site}-p1.json")
        put(app / f"{packs.PAKS}/sites/{site}/pakchunk9-Windows.pak")
    for site, key in (("same", "a1"), ("older", "b2")):
        release._write_json(app / packs.index_name(site), {"compat": key})
    put(app / "WindSimUE/Saved/settings.json")

    before = files(app)
    harness(list=listed)
    assert files(app) == before  # Not a folder of the game: nothing is touched

    put(app / "package.json", {})
    harness(list=listed)
    left = files(app)
    assert sorted(listed.read_text().split()) == ["-", "-", "inside", "older"]
    assert not [n for n in left if "older" in n or "inside" in n]
    assert len([n for n in left if "same" in n]) == 4

    harness(remove="yes")
    left = files(app)
    assert not [n for n in left if "same" in n]
    assert {f"sites/{base}/manifest.json", "WindSimUE/Saved/settings.json"} <= left
