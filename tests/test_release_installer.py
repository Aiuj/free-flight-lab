"""The Windows installer refuses a package that was not checked (P4-B6)."""

from __future__ import annotations

import hashlib
import json
import re
import subprocess
from pathlib import Path

import pytest

from tools.release import installer


@pytest.fixture
def package(tmp_path: Path) -> Path:
    (tmp_path / "sites").mkdir()
    (tmp_path / "FreeFlightLab.exe").write_bytes(b"game")
    (tmp_path / "sites/a.json").write_bytes(b"{}")
    index = {
        "schema": "windsim-standalone",
        "schema_version": 1,
        "complete": True,
        "files": {"sites/a.json": hashlib.sha256(b"{}").hexdigest()},
    }
    (tmp_path / "package.json").write_text(json.dumps(index), encoding="utf-8")
    return tmp_path


def test_a_checked_package_is_accepted(package: Path) -> None:
    assert installer.check(package)["complete"]


def test_a_modified_file_is_refused(package: Path) -> None:
    (package / "sites/a.json").write_bytes(b"[]")
    with pytest.raises(ValueError, match="modified"):
        installer.check(package)


def test_an_added_file_is_refused(package: Path) -> None:
    (package / "sites/track.igc").write_bytes(b"x")
    with pytest.raises(ValueError, match="Unknown file"):
        installer.check(package)


def test_an_incomplete_package_is_refused(package: Path) -> None:
    index = json.loads((package / "package.json").read_text(encoding="utf-8"))
    index["complete"] = False
    (package / "package.json").write_text(json.dumps(index), encoding="utf-8")
    with pytest.raises(ValueError, match="complete"):
        installer.check(package)


def test_the_version_is_checked_and_passed_to_the_compiler(tmp_path: Path) -> None:
    line = installer.command(tmp_path / "ISCC.exe", tmp_path, tmp_path, "1.2.3-alpha", "a1")
    assert "/DNumericVersion=1.2.3" in line
    assert "/DCompat=a1" in line
    with pytest.raises(ValueError):
        installer.numeric_version('1.2" /x')


def test_the_installer_never_takes_the_saved_folders() -> None:
    script = installer.SCRIPT.read_text(encoding="utf-8")
    assert r'Excludes: "\Saved,\Engine\Saved,\WindSimUE\Saved"' in script
    assert "PrivilegesRequired=lowest" in script


def test_an_update_removes_the_program_under_its_old_name() -> None:
    script = installer.SCRIPT.read_text(encoding="utf-8")
    for old in (r"{app}\WindSimUE.exe", r"{app}\WindSimUE\Binaries\Win64\WindSimUE.exe"):
        assert f'Type: files; Name: "{old}"' in script
    assert "UnregisterMetaLink(MetaCoreData, OldGameProgram)" in script
    assert '#include "steam_vr.iss"' in script
    assert "RegisterSteamVr(" in script
    assert "UnregisterSteamVr(" in script
    # The settings and flights of the player are in this folder: it keeps its name.
    assert not re.search(r'Name: "\{app\}\\WindSimUE(\\Saved)?"', script)


def test_the_installer_script_compiles_with_inno_setup(tmp_path: Path) -> None:
    try:
        compiler = installer.find_compiler()
    except FileNotFoundError:
        pytest.skip("Inno Setup 6 is not installed")
    pkg = tmp_path / "pkg"
    card = tmp_path / "card"
    grid = tmp_path / "grid"
    out = tmp_path / "out"
    pkg.mkdir()
    card.mkdir()
    grid.mkdir()
    out.mkdir()
    (pkg / "FreeFlightLab.exe").write_bytes(b"game")
    (pkg / "LISEZ-MOI.txt").write_text("readme", encoding="utf-8")
    (pkg / "ATTRIBUTIONS.txt").write_text("credits", encoding="utf-8")
    (card / "original.jpg").write_bytes(b"img")
    (out / "catalog.json").write_text("{}", encoding="utf-8")
    (grid / "2672438044p.jpg").write_bytes(b"img")
    cmd = installer.command(compiler, pkg, out, "0.1.0-alpha", "a1")
    cmd = [
        f"/DCardDir={card}"
        if arg.startswith("/DCardDir=")
        else f"/DSteamGridDir={grid}"
        if arg.startswith("/DSteamGridDir=")
        else arg
        for arg in cmd
    ]
    subprocess.run(cmd, check=True)
    assert (out / "FreeFlightLab-0.1.0-alpha-win64-setup.exe").is_file()
