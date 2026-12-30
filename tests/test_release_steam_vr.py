"""The installer registers the game in the SteamVR library via .vrmanifest (P4-B15).

A harness compiled from the same Inno Setup include writes into a temporary folder and calls a
stub command instead of the real SteamVR installation.
"""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import pytest

from tools.release import installer

INCLUDE = installer.SCRIPT.with_name("steam_vr.iss")
HARNESS = """[Setup]
AppName=SteamVrHarness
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
  Mode, Manifest, Exe, WorkDir, Image, PathReg, VrPaths, OutFile, Found: String;
  Ok: Boolean;
begin
  Mode := ExpandConstant('{{param:mode|register}}');
  Manifest := ExpandConstant('{{param:manifest|}}');
  Exe := ExpandConstant('{{param:exe|}}');
  WorkDir := ExpandConstant('{{param:workdir|}}');
  Image := ExpandConstant('{{param:image|}}');
  PathReg := ExpandConstant('{{param:pathreg|}}');
  VrPaths := ExpandConstant('{{param:vrpaths|}}');
  OutFile := ExpandConstant('{{param:out|}}');
  if Mode = 'find' then begin
    Found := FindSteamVrPathReg(VrPaths, False);
    if OutFile <> '' then
      SaveStringToFile(OutFile, Found, False);
  end else if Mode = 'remove' then begin
    UnregisterSteamVr(Manifest, PathReg);
  end else begin
    Ok := RegisterSteamVr(Manifest, Exe, WorkDir, Image, PathReg);
    if OutFile <> '' then begin
      if Ok then
        SaveStringToFile(OutFile, 'ok', False)
      else
        SaveStringToFile(OutFile, 'fail', False);
    end;
  end;
  Result := False;
end;
"""
EXE = r"C:\Jeux d'été\Free Flight Lab\FreeFlightLab.exe"
WORKDIR = r"C:\Jeux d'été\Free Flight Lab"


@pytest.fixture(scope="module")
def harness(tmp_path_factory: pytest.TempPathFactory) -> Path:
    try:
        compiler = installer.find_compiler()
    except FileNotFoundError:
        pytest.skip("Inno Setup 6 is not installed")
    folder = tmp_path_factory.mktemp("steamvr_harness")
    script = folder / "harness.iss"
    script.write_text(HARNESS.format(out=folder, include=INCLUDE), encoding="utf-8-sig")
    subprocess.run([str(compiler), "/Qp", str(script)], check=True)
    return folder / "harness.exe"


def run(harness: Path, **values: object) -> None:
    line = [str(harness), "/VERYSILENT", "/SUPPRESSMSGBOXES"]
    line += [f"/{name}={value}" for name, value in values.items()]
    assert subprocess.run(line, timeout=120).returncode == 1


def test_find_vrpathreg_from_openvrpaths(harness: Path, tmp_path: Path) -> None:
    runtime = tmp_path / "Steam Library" / "SteamVR"
    vrpathreg = runtime / "bin" / "win64" / "vrpathreg.exe"
    vrpathreg.parent.mkdir(parents=True)
    vrpathreg.write_bytes(b"stub")

    vrpaths = tmp_path / "openvrpaths.vrpath"
    vrpaths.write_text(
        json.dumps({"config": [str(tmp_path / "config")], "runtime": [str(runtime)]}),
        encoding="utf-8",
    )
    out = tmp_path / "found.txt"
    run(harness, mode="find", vrpaths=vrpaths, out=out)
    assert out.read_text(encoding="utf-8").strip() == str(vrpathreg)


def test_register_and_unregister_steamvr_manifest(harness: Path, tmp_path: Path) -> None:
    log_file = tmp_path / "vrpathreg.log"
    stub = tmp_path / "vrpathreg.cmd"
    stub.write_text(f'@echo off\r\necho %*>>"{log_file}"\r\nexit /b 0\r\n', encoding="ascii")

    image = tmp_path / "cover.png"
    image.write_bytes(b"png")
    manifest = tmp_path / "free-flight-lab.vrmanifest"
    status = tmp_path / "status.txt"

    run(
        harness,
        mode="register",
        manifest=manifest,
        exe=EXE,
        workdir=WORKDIR,
        image=image,
        pathreg=stub,
        out=status,
    )

    assert status.read_text(encoding="utf-8").strip() == "ok"
    data = json.loads(manifest.read_text(encoding="utf-8"))
    assert data["source"] == "builtin"
    assert len(data["applications"]) == 1
    app = data["applications"][0]
    assert app["app_key"] == "free-flight-lab.pcvr"
    assert app["launch_type"] == "binary"
    assert app["binary_path_windows"] == EXE
    assert app["working_directory"] == WORKDIR
    assert app["arguments"] == "-vr"
    assert app["image_path"] == str(image)
    assert app["strings"]["en_us"]["name"] == "Free Flight Lab"
    assert app["strings"]["fr_fr"]["name"] == "Free Flight Lab"

    run(harness, mode="remove", manifest=manifest, pathreg=stub)

    assert not manifest.exists()
    calls = log_file.read_text(encoding="utf-8").splitlines()
    assert calls == [f'addmanifest "{manifest}"', f'removemanifest "{manifest}"']


def test_nothing_is_written_without_steamvr(harness: Path, tmp_path: Path) -> None:
    manifest = tmp_path / "free-flight-lab.vrmanifest"
    status = tmp_path / "status.txt"
    run(
        harness,
        mode="register",
        manifest=manifest,
        exe=EXE,
        workdir=WORKDIR,
        pathreg=tmp_path / "missing.exe",
        out=status,
    )
    assert status.read_text(encoding="utf-8").strip() == "fail"
    assert not manifest.exists()
