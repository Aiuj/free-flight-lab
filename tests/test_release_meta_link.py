"""The installer writes the entry of the game in the Meta Horizon Link library (P4-B8).

A harness compiled from the same code writes into a temporary folder and stops before it installs
anything. The real folder of the Link app is never touched.
"""

from __future__ import annotations

import hashlib
import json
import subprocess
from pathlib import Path

import pytest

from tools.release import installer

INCLUDE = installer.SCRIPT.with_name("meta_link.iss")
HARNESS = """[Setup]
AppName=MetaLinkHarness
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
  Core, Exe: String;
begin
  Core := ExpandConstant('{{param:core}}');
  Exe := ExpandConstant('{{param:exe}}');
  if ExpandConstant('{{param:remove|no}}') = 'yes' then
    UnregisterMetaLink(Core, Exe)
  else
    RegisterMetaLink(Core, Exe, ExpandConstant('{{param:card}}'));
  Result := False;
end;
"""
EXE = r"C:\Jeux d'été\Free Flight Lab\FreeFlightLab.exe"
NAME = "C_Jeuxd'été_FreeFlightLab_FreeFlightLab"


@pytest.fixture(scope="module")
def harness(tmp_path_factory: pytest.TempPathFactory) -> Path:
    try:
        compiler = installer.find_compiler()
    except FileNotFoundError:
        pytest.skip("Inno Setup 6 is not installed")
    folder = tmp_path_factory.mktemp("harness")
    script = folder / "harness.iss"
    script.write_text(HARNESS.format(out=folder, include=INCLUDE), encoding="utf-8-sig")
    subprocess.run([str(compiler), "/Qp", str(script)], check=True)
    return folder / "harness.exe"


def run(harness: Path, **values: object) -> None:
    line = [str(harness), "/VERYSILENT", "/SUPPRESSMSGBOXES"]
    line += [f"/{name}={value}" for name, value in values.items()]
    # InitializeSetup returns False: the harness always ends with the code of a cancelled setup.
    assert subprocess.run(line, timeout=120).returncode == 1


def test_the_entry_starts_the_game_in_vr_and_is_removed(harness: Path, tmp_path: Path) -> None:
    core, card = tmp_path / "CoreData", tmp_path / "card"
    (core / "Manifests").mkdir(parents=True)
    card.mkdir()
    (card / "original.jpg").write_bytes(b"picture")
    other = core / "Manifests/other-app.json"
    other.write_text("{}", encoding="utf-8")

    run(harness, core=core, exe=EXE, card=card)

    app = json.loads((core / f"Manifests/{NAME}.json").read_text(encoding="utf-8"))
    assert app["canonicalName"] == NAME
    assert app["displayName"] == "Free Flight Lab"
    assert app["launchFile"] == EXE
    assert app["launchParameters"] == " WindSimUE -vr"
    assets = json.loads((core / f"Manifests/{NAME}_assets.json").read_text(encoding="utf-8"))
    assert assets["files"] == {"original.jpg": hashlib.sha256(b"picture").hexdigest()}
    assert assets["versionCode"] == int(assets["version"]) > 1_700_000_000
    images = core / f"Software/StoreAssets/{NAME}_assets"
    assert (images / "original.jpg").read_bytes() == b"picture"

    run(harness, core=core, exe=EXE, remove="yes")

    assert sorted(p.name for p in (core / "Manifests").iterdir()) == ["other-app.json"]
    assert not images.exists()


def test_nothing_is_written_without_link(harness: Path, tmp_path: Path) -> None:
    core = tmp_path / "CoreData"
    run(harness, core=core, exe=EXE, card=tmp_path)
    assert not core.exists()
