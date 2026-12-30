# Building from source

For contributors. To play only, read the [player guide](../player-guide.md): you need none of this.

> **Known limit.** The project is built every day on one PC. Nobody has yet built the whole game from a fresh clone on another one. If a step fails, open an issue with its output. Python and C++ (levels 1 and 2) are the best place to start.

## Choose your level

| Level | You can | You need |
|---|---|---|
| 1. Python tools | Work on the site pipeline, analysis and documentation, run the Python tests | Git, [uv](https://docs.astral.sh/uv/) |
| 2. Simulation | Work on the flight model and the air, run flights without graphics | Level 1, Windows, Visual Studio 2026 with C++ |
| 3. The game | Work on graphics, menus and VR, build the packaged game | Level 2, Unreal Engine 5.8, a DirectX 12 card, about 40 GB of disk besides Unreal |

Use PowerShell 7 on Windows 10 or 11. Installation commands for each tool are in [local-setup.md](local-setup.md), which records the maintainer's PC. Your folders may differ.

## Before you start

```powershell
git lfs install
git clone https://github.com/Aiuj/free-flight-lab.git
cd free-flight-lab
```

The repository is private for now, so you need an invitation. Keep the path short, because Unreal has trouble with long ones.

The scripts expect a `D:` drive. Without one, set your own folders once, then open a new terminal:

```powershell
[Environment]::SetEnvironmentVariable('WINDSIM_DATA',    'C:\windsim\data',    'User')  # downloads
[Environment]::SetEnvironmentVariable('WINDSIM_CACHE',   'C:\windsim\cache',   'User')  # can be rebuilt
[Environment]::SetEnvironmentVariable('WINDSIM_PRIVATE', 'C:\windsim\private', 'User')  # real tracks, never shared
```

`WINDSIM_UE_DIR` gives the folder of Unreal if it is not `C:\Program Files\Epic Games\UE_5.8`. `.\scripts\env.ps1` prints what the scripts will use.

## Level 1: Python tools

```powershell
uv sync                                              # Python 3.13 and the packages
.\scripts\test.ps1 -SkipCpp                          # Python tests
uv run python -m tools.analysis.demo --out build/demo # a flight, with plots in build/demo
```

Always use `uv run`, never `python` or `pip` alone. Tests that need site data are skipped when it is missing.

## Level 2: the simulation

```powershell
.\scripts\build.ps1 -Preset win-release   # library, command line and tests
.\scripts\test.ps1  -Preset win-release   # C++ and Python tests
.\scripts\ci.ps1                          # everything a pull request must pass
```

| Preset | For |
|---|---|
| `win-release` | Normal use, and Unreal *Shipping* |
| `win-dev` | What Unreal links in development |
| `win-debug` | Debugging. Slow |
| `win-release-core` | Proves that the core builds without paragliding |

Fly without graphics with `build\win-release\apps\windsim-cli\windsim-cli.exe`.

## Level 3: the game

Relief, photos and generated assets are not in Git, for size and licence reasons. You make them once. Close the Unreal editor first.

**1. Build the code.**

```powershell
.\scripts\unreal.ps1 build
```

**2. Build the data of a site.** This downloads IGN open data: 1 to 3 GB per site, and about 2 GB once processed. La Romanière is the smallest and the default level.

```powershell
uv run python -m tools.site_pipeline.build_site --site romaniere-barres-rouges
uv run python -m tools.windninja.library --site romaniere-barres-rouges   # needs WindNinja 4.0.0
uv run python -m tools.thermals.build    --site romaniere-barres-rouges
uv run python -m tools.routes.propose    --site romaniere-barres-rouges
```

Other sites: `annecy-planfait`, `moustiers-verdon`, `aiguines-verdon`. A new one: [adding-a-site.md](adding-a-site.md).

**3. Generate the Unreal content.**

```powershell
.\scripts\unreal.ps1 generate-p1                          # level of La Romanière
.\scripts\unreal.ps1 generate-site -Site annecy-planfait  # level of any other site you built
.\scripts\unreal.ps1 generate-pilot                       # pilots
.\scripts\unreal.ps1 generate-clouds                      # cloud material
uv run python -m tools.site_pipeline.region               # data of the start map
.\scripts\unreal.ps1 generate-region                      # start map
```

Without the start map, the menu keeps a plain background. Better trees and rocks from Fab are optional ([guide](photorealistic-assets.md)). They must not be committed.

**4. Test and package.**

```powershell
.\scripts\unreal.ps1 test                 # automation tests, without a window
.\scripts\unreal.ps1 package              # build\packages, uses the data of this repository
.\scripts\unreal.ps1 package -Standalone  # build\standalone, for a PC without the repository
```

`-Standalone` needs La Romanière and every site of [site_packs.json](../../tools/release/site_packs.json). `build\standalone\Windows` holds the game with La Romanière, and `build\standalone\packs\<id>` what each other site adds ([ADR-0036](../decisions/0036-site-packs.md)). To try a site there, copy the content of its pack folder over the game. It adds the site data, the generic wing, the tester texts and the VR launcher, and refuses a package with a missing file or private data.

**The Windows installer** wraps that package. It needs Inno Setup 6, which installs for your account only:

```powershell
winget install --id JRSoftware.InnoSetup -e --version 6.7.3
.\scripts\unreal.ps1 installer -Version 0.2.0-alpha   # build\installer
```

`build\installer` then holds the setup program and a folder `sites-<key>` with one archive for each other site. Publish the files of that folder in a GitHub release with this name **before** the installer, and never replace one: the game downloads them from there and checks their digest. An archive that is already online does not change and needs no upload.

To try the download without publishing, serve that folder and start the game with `-WindSimSitesUrl=http://127.0.0.1:<port>`.

It refuses a package that is incomplete or changed since its check, and leaves out the `Saved` folders of a package that was played. The installer is not signed. `WINDSIM_ISCC` names `ISCC.exe` if it is somewhere else.

### Build and launch in VS Code

Open the repository folder in VS Code and install the Microsoft C/C++ extension for the launch configurations. Complete the site-data and Unreal-content steps above first. In **Terminal → Run Build Task**, choose **Unreal: Build Editor** to build the editor target, or **Unreal: Package Win64 Development** to build the playable package. The package task is the default build task (Ctrl+Shift+B). Close any running Unreal Editor before building or packaging.

In **Run and Debug**, select **Free Flight Lab — Desktop** or **Free Flight Lab — VR** to launch the existing package with F5. The **Build package and launch** variants run the package task first. If the task fails, resolve the error before launching: an existing package may be out of date. Packaging can take a while; rebuilding the editor alone does not update the packaged game. The desktop configuration disables the headset; for VR, start Meta Horizon Link first. Both use `build/packages/Windows/FreeFlightLab.exe` and can debug native C++ with the C/C++ extension. Generated site assets and data remain prerequisites, and the VR experience requires a headset check.

If a copied build folder still points to a different checkout, run `./scripts/build.ps1 -Preset win-dev -Clean` before packaging. The other CMake presets can be rebuilt with the same command and their respective preset names. A copied Python environment may also need to be recreated with `uv sync` from this checkout.

## Start what you built

```powershell
# On the screen
.\build\packages\Windows\FreeFlightLab.exe
.\build\packages\Windows\FreeFlightLab.exe -windowed -ResX=1600 -ResY=900

# In the headset, with Meta Horizon Link running (72 Hz by default)
.\build\packages\Windows\FreeFlightLab.exe -vr
.\build\packages\Windows\FreeFlightLab.exe -vr -WindSimProfile=VrQuality90Hz
```

In the monolithic Windows game, `WindSimUE.cpp` sets the [Toolkit manifest variable](https://github.com/mbucchia/OpenXR-Toolkit/blob/main/XR_APILAYER_MBUCCHIA_toolkit/XR_APILAYER_MBUCCHIA_toolkit.json) at `EarliestPossiblePluginsLoaded`, before OpenXRHMD loads at `PostConfigInit`. Check the packaged log for `OpenXR Toolkit: bypass requested` before OpenXR initialization. Add `-AllowOpenXRToolkit` to leave the environment unchanged. Editor sessions are unaffected.

**Without `-vr` the game always opens on the screen.** `-nohmd` keeps it from looking for a headset at all. `-log` opens a console with the log.

`.\scripts\link-card.ps1` gives the package a name and a picture in the app list of Meta Quest Link. `-Restore` undoes it.

Useful for reviews:

| Option | Does |
|---|---|
| `-WindSimPage=map`, `launches`, `site`, `air` or `controls` | Opens that page |
| `-WindSimPageSite=<n>`, `-WindSimPageRow=<n>` | Selects a site or a row on that page |
| `-WindSimTurn=<yaw>,<pitch>` | Holds the 3D model of the page still, in degrees |
| `-WindSimLang=fr` or `en` | Starts in that language |
| `-WindSimSkipIntro` | Skips the menus |
| `-WindSimWing=<id>` | Flies a wing of `equipment/paragliding/catalog.json` |
| `-WindSimGuide`, `-WindSimFlow` | Turns the guided flight on with its arrows, shows the air |
| `-WindSimScenario=<file>` | Flies the day of a scenario file |
| `-WindSimReplay=<file>` | Flies a trace again |
| `-WindSimShot=<file>` | Takes a picture |

More options are described with each feature in [flight-handling.md](flight-handling.md).

## Before a pull request

Read [CONTRIBUTING.md](../../CONTRIBUTING.md). In short: open an issue first, run `.\scripts\ci.ps1` and, for Unreal changes, `.\scripts\unreal.ps1 test`. Say in the pull request what you could not check, such as the headset.
