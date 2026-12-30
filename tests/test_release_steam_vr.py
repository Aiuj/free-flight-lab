"""The installer registers the game in SteamVR (appconfig.json + .vrmanifest) and Steam
(userdata/<id>/config/shortcuts.vdf) (P4-B15).

A harness compiled from the same Inno Setup include writes into a temporary folder. The real
Steam / SteamVR folders are never touched.
"""

from __future__ import annotations

import json
import shutil
import subprocess
import time
from collections.abc import Iterator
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
  Mode, Manifest, Exe, WorkDir, Image, ConfigDir, SteamDir, GridDir, VrPaths, OutFile, Found: String;
  Ok: Boolean;
begin
  Mode := ExpandConstant('{{param:mode|register}}');
  Manifest := ExpandConstant('{{param:manifest|}}');
  Exe := ExpandConstant('{{param:exe|}}');
  WorkDir := ExpandConstant('{{param:workdir|}}');
  Image := ExpandConstant('{{param:image|}}');
  ConfigDir := ExpandConstant('{{param:configdir|}}');
  SteamDir := ExpandConstant('{{param:steamdir|}}');
  GridDir := ExpandConstant('{{param:griddir|}}');
  VrPaths := ExpandConstant('{{param:vrpaths|}}');
  OutFile := ExpandConstant('{{param:out|}}');
  if Mode = 'find' then begin
    Found := FindSteamVrConfigDir(VrPaths, False);
    if OutFile <> '' then
      SaveStringToFile(OutFile, Found, False);
  end else if Mode = 'remove' then begin
    UnregisterSteamVr(Manifest, ConfigDir);
  end else if Mode = 'shortcut_add' then begin
    Ok := UpdateSteamLibraryShortcuts(SteamDir, Exe, WorkDir, GridDir, True);
    if OutFile <> '' then begin
      if Ok then SaveStringToFile(OutFile, 'ok', False)
      else SaveStringToFile(OutFile, 'fail', False);
    end;
  end else if Mode = 'steam_running' then begin
    if IsSteamRunning(SteamDir, StrToInt(ExpandConstant('{{param:pid|0}}'))) then
      SaveStringToFile(OutFile, 'yes', False)
    else SaveStringToFile(OutFile, 'no', False);
  end else if Mode = 'steam_close' then begin
    if CloseSteam(SteamDir, StrToInt(ExpandConstant('{{param:pid|0}}')),
       StrToInt(ExpandConstant('{{param:timeout|0}}'))) then
      SaveStringToFile(OutFile, 'closed', False)
    else SaveStringToFile(OutFile, 'open', False);
  end else if Mode = 'shortcut_remove' then begin
    UpdateSteamLibraryShortcuts(SteamDir, Exe, WorkDir, GridDir, False);
  end else begin
    Ok := RegisterSteamVr(Manifest, Exe, WorkDir, Image, ConfigDir);
    if OutFile <> '' then begin
      if Ok then SaveStringToFile(OutFile, 'ok', False)
      else SaveStringToFile(OutFile, 'fail', False);
    end;
  end;
  Result := False;
end;
"""
EXE = r"C:\Jeux\Free Flight Lab\FreeFlightLab.exe"
WORKDIR = r"C:\Jeux\Free Flight Lab"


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


def test_find_config_dir_from_openvrpaths(harness: Path, tmp_path: Path) -> None:
    cfg = tmp_path / "Steam" / "config"
    cfg.mkdir(parents=True)
    vrpaths = tmp_path / "openvrpaths.vrpath"
    vrpaths.write_text(
        json.dumps({"config": [str(cfg)], "runtime": [str(tmp_path / "SteamVR")]}),
        encoding="utf-8",
    )
    out = tmp_path / "found.txt"
    run(harness, mode="find", vrpaths=vrpaths, out=out)
    assert out.read_text(encoding="utf-8").strip() == str(cfg)


def test_register_and_unregister_steamvr_appconfig(harness: Path, tmp_path: Path) -> None:
    cfg = tmp_path / "config"
    cfg.mkdir()
    existing_manifest = r"C:\Program Files (x86)\Steam\config\steamapps.vrmanifest"
    (cfg / "appconfig.json").write_text(
        json.dumps({"manifest_paths": [existing_manifest]}),
        encoding="utf-8",
    )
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
        configdir=cfg,
        out=status,
    )

    assert status.read_text(encoding="utf-8").strip() == "ok"
    data = json.loads(manifest.read_text(encoding="utf-8"))
    app = data["applications"][0]
    assert app["app_key"] == "free-flight-lab.pcvr"
    assert app["binary_path_windows"] == EXE
    assert app["arguments"] == "-vr"
    assert app["image_path"] == str(image)

    appconfig = json.loads((cfg / "appconfig.json").read_text(encoding="utf-8"))
    assert appconfig["manifest_paths"] == [existing_manifest, str(manifest)]

    # Re-registering does not duplicate the entry.
    run(
        harness,
        mode="register",
        manifest=manifest,
        exe=EXE,
        workdir=WORKDIR,
        image=image,
        configdir=cfg,
        out=status,
    )
    appconfig = json.loads((cfg / "appconfig.json").read_text(encoding="utf-8"))
    assert appconfig["manifest_paths"] == [existing_manifest, str(manifest)]

    # Unregistering removes only Free Flight Lab and preserves Steam's manifest.
    run(harness, mode="remove", manifest=manifest, configdir=cfg)
    assert not manifest.exists()
    appconfig = json.loads((cfg / "appconfig.json").read_text(encoding="utf-8"))
    assert appconfig["manifest_paths"] == [existing_manifest]


def test_steam_shortcuts_vdf_preserves_other_games_and_cleans_up(
    harness: Path, tmp_path: Path
) -> None:
    steam = tmp_path / "Steam"
    user_cfg = steam / "userdata" / "123456" / "config"
    user_cfg.mkdir(parents=True)
    # Pre-populate shortcuts.vdf with an existing Non-Steam Game ("Other Sim").
    other_entry = (
        b"\x000\x00"
        b"\x01AppName\x00Other Sim\x00"
        b'\x01Exe\x00"C:\\Other\\sim.exe"\x00'
        b"\x00tags\x00\x08"
        b"\x08"
    )
    shortcuts_path = user_cfg / "shortcuts.vdf"
    shortcuts_path.write_bytes(b"\x00shortcuts\x00" + other_entry + b"\x08\x08")
    grid_src = tmp_path / "grid_src"
    grid_src.mkdir()
    (grid_src / "2672438044p.jpg").write_bytes(b"cover")
    (grid_src / "2672438044_hero.jpg").write_bytes(b"hero")

    status = tmp_path / "status.txt"
    run(
        harness,
        mode="shortcut_add",
        steamdir=steam,
        griddir=grid_src,
        exe=EXE,
        workdir=WORKDIR,
        out=status,
    )
    assert status.read_text(encoding="utf-8").strip() == "ok"

    blob = shortcuts_path.read_bytes()
    assert b"\x01AppName\x00Other Sim\x00" in blob
    assert b"\x01AppName\x00Free Flight Lab\x00" in blob
    assert b"\x01LaunchOptions\x00-vr\x00" in blob
    assert b"\x02OpenVR\x00\x01\x00\x00\x00" in blob
    assert (user_cfg / "grid" / "2672438044p.jpg").read_bytes() == b"cover"
    assert (user_cfg / "grid" / "2672438044_hero.jpg").read_bytes() == b"hero"

    # Adding again must not duplicate Free Flight Lab.
    run(
        harness,
        mode="shortcut_add",
        steamdir=steam,
        griddir=grid_src,
        exe=EXE,
        workdir=WORKDIR,
        out=status,
    )
    assert shortcuts_path.read_bytes().count(b"\x01AppName\x00Free Flight Lab\x00") == 1

    # Removing deletes Free Flight Lab and its grid images, leaving Other Sim intact.
    run(harness, mode="shortcut_remove", steamdir=steam, griddir=grid_src, exe=EXE, workdir=WORKDIR)
    blob_after = shortcuts_path.read_bytes()
    assert b"\x01AppName\x00Other Sim\x00" in blob_after
    assert b"Free Flight Lab" not in blob_after
    assert not (user_cfg / "grid" / "2672438044p.jpg").exists()


def test_nothing_is_written_without_steamvr(harness: Path, tmp_path: Path) -> None:
    manifest = tmp_path / "free-flight-lab.vrmanifest"
    status = tmp_path / "status.txt"
    run(
        harness,
        mode="register",
        manifest=manifest,
        exe=EXE,
        workdir=WORKDIR,
        configdir=tmp_path / "missing",
        out=status,
    )
    assert status.read_text(encoding="utf-8").strip() == "fail"
    assert not manifest.exists()


# Steam reads shortcuts.vdf only when it starts: an entry written while it is open stays invisible
# until it is restarted, so the installer must know that it runs and wait until it has ended.


@pytest.fixture
def fake_steam(tmp_path: Path) -> Iterator[tuple[Path, subprocess.Popen[bytes]]]:
    """A program named steam.exe that runs for a minute and ignores -shutdown."""
    steam = tmp_path / "Steam"
    steam.mkdir()
    shutil.copy(r"C:\Windows\System32\PING.EXE", steam / "steam.exe")
    process = subprocess.Popen(
        [str(steam / "steam.exe"), "-n", "60", "127.0.0.1"], stdout=subprocess.DEVNULL
    )
    yield steam, process
    process.kill()
    process.wait()


def test_running_steam_is_recognised(
    harness: Path, tmp_path: Path, fake_steam: tuple[Path, subprocess.Popen[bytes]]
) -> None:
    steam, process = fake_steam
    out = tmp_path / "running.txt"

    run(harness, mode="steam_running", steamdir=steam, pid=process.pid, out=out)
    assert out.read_text(encoding="utf-8") == "yes"

    # The number that Steam left in the registry now belongs to another program.
    run(harness, mode="steam_running", steamdir=tmp_path, pid=process.pid, out=out)
    assert out.read_text(encoding="utf-8") == "no"

    process.kill()
    process.wait()
    run(harness, mode="steam_running", steamdir=steam, pid=process.pid, out=out)
    assert out.read_text(encoding="utf-8") == "no"


def test_closing_steam_waits_for_its_end_and_never_kills_it(
    harness: Path, tmp_path: Path, fake_steam: tuple[Path, subprocess.Popen[bytes]]
) -> None:
    steam, process = fake_steam
    out = tmp_path / "closed.txt"

    run(harness, mode="steam_close", steamdir=steam, pid=process.pid, timeout=500, out=out)
    assert out.read_text(encoding="utf-8") == "open"
    assert process.poll() is None

    line = [str(harness), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/mode=steam_close"]
    line += [f"/steamdir={steam}", f"/pid={process.pid}", "/timeout=30000", f"/out={out}"]
    out.unlink()
    waiting = subprocess.Popen(line)
    time.sleep(2)
    assert waiting.poll() is None and not out.exists()
    process.kill()
    waiting.wait(timeout=60)
    assert out.read_text(encoding="utf-8") == "closed"
