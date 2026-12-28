# Local Workstation Setup

> **This page records the maintainer's PC.** Contributors start with [Building from source](building-from-source.md) and come here for the install command of a tool. Players need none of this: see the [player guide](../player-guide.md).
>
> What to install on the development workstation, and how, so that the AI coding agents (Claude Code, Codex, Antigravity) can build, test and package the project. The owner runs the steps marked **admin**, because they need administrator rights or a licence decision. Agents follow [AGENTS.md](../../AGENTS.md) and may check the result with §5.

| | |
|---|---|
| Checked on | 2026-12-21, on the project workstation |
| Machine | Windows 11 Pro, AMD Ryzen 9 9950X, 32 GB RAM, NVIDIA RTX 5080, Meta Quest 3 |
| Shell | PowerShell 7. Run admin steps in a PowerShell window started with "Run as administrator" |

---

## 1. Status at a glance

| Tool | Needed for | Status on 2026-12-21 | Action |
|---|---|---|---|
| Visual Studio 2026 with MSVC 14.50/14.52, Windows SDK, CMake, Ninja, clang-format | All C++ and Unreal builds | **Installed & verified (X0)** | Done |
| Unreal Engine 5.8.4 | Unreal host | Installed, `C:\Program Files\Epic Games\UE_5.8` | §2.2 check options |
| uv | All Python tools | Installed (`%LOCALAPPDATA%\hermes\bin\uv.exe`) | §2.3 optional standalone reinstall |
| Python 3.13 | Python tools | Installed by uv (`3.13.10`) | Done |
| Git and Git LFS | Version control | Installed (Git 2.52, LFS 3.7.1) | Done |
| Meta Horizon Link (Quest Link) | PCVR | Installed, active OpenXR runtime | §2.5 check |
| NVIDIA driver | Rendering | Installed (32.0.16.2147) | §2.5 record version |
| WindNinja 4.0.0 | Ridge wind experiment (P0-F) | **Installed & verified (X7)** | Done |
| Windows long paths | Unreal and deep build trees | **Enabled (`LongPathsEnabled=1`)** | Done |
| Data folders and environment variables | Data, cache, private tracks | **Configured (`D:\windsim\*`, X5)** | Done |
| Claude Code, Codex, Antigravity | Development | Installed | §4 |
| ParaView, QGIS | Optional viewing by the owner | Optional | §2.7, optional |

---

## 2. Tools

### 2.1 Visual Studio 2026 Community — admin, required

The installed UE 5.8.4 states its own requirements in `Engine\Config\Windows\Windows_SDK.json`:

| Item | Requirement read from UE 5.8.4 |
|---|---|
| Preferred MSVC | 14.50 (Visual Studio 2026), or 14.44 (Visual Studio 2022 17.14) |
| Banned MSVC builds | 14.50.0–14.50.35722 (internal compiler errors), 14.44.0–14.44.35210, 14.40–14.43, 14.39 |
| Minimum Visual Studio | 2022 17.8, or 2026 18.0 |
| Windows SDK | 10.0.22621.0 preferred (minimum 10.0.19041.0) |
| Clang (only if building with clang) | 20.1 preferred, 18.1.8 minimum |

**Choice: Visual Studio Community 2026** (winget lists 18.13.2), with MSVC 14.50 at build 35723 or later. CMake, Ninja and clang-format come with Visual Studio, so the project uses no separate copies.

**Licence.** Visual Studio Community is free for individuals and small organizations, but larger organizations need Professional or Enterprise. Check the Community licence terms against your situation before installing. If you need Professional, replace `Community` with `Professional` in the package ID below.

Install from an administrator PowerShell:

```powershell
winget install --id Microsoft.VisualStudio.Community --source winget --accept-package-agreements --accept-source-agreements --override "--passive --wait --norestart --includeRecommended `
  --add Microsoft.VisualStudio.Workload.NativeDesktop `
  --add Microsoft.VisualStudio.Workload.NativeGame `
  --add Microsoft.VisualStudio.Workload.ManagedDesktop `
  --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
  --add Microsoft.VisualStudio.Component.VC.14.50.18.0.x86.x64 `
  --add Microsoft.VisualStudio.Component.Windows11SDK.22621 `
  --add Microsoft.VisualStudio.Component.VC.CMake.Project `
  --add Microsoft.VisualStudio.Component.VC.Llvm.Clang `
  --add Microsoft.Net.Component.4.6.2.TargetingPack `
  --add Component.Unreal.Ide `
  --add Component.Unreal.Debugger"
```

The component list comes from the "VisualStudioSuggestedComponents" of UE 5.8.4, plus CMake/Ninja (`VC.CMake.Project`) and clang-format (`VC.Llvm.Clang`). If the installer rejects one of the IDs, open the Visual Studio Installer, choose **Modify** and tick the same items by name: "Desktop development with C++", "Game development with C++" (with the Unreal Engine installer and debugger options), ".NET desktop development", "MSVC v14.50 x64/x86 build tools", "Windows 11 SDK (10.0.22621.0)", "C++ CMake tools for Windows", "C++ Clang tools for Windows". Restart Windows afterwards.

### 2.2 Unreal Engine 5.8.4 — installed

Installed from the Epic Games Launcher. In the launcher, under **Library → 5.8 → Options**, keep:

- **Core components**, **Starter Content** and **Templates and Feature Packs**;
- **Editor symbols for debugging** (large, but needed to read crash call stacks);
- **Target platforms**: none besides Windows. Android or Linux are not needed for PCVR.

Do not move or modify the engine folder: agents rely on `C:\Program Files\Epic Games\UE_5.8`. Unreal ships its own Python 3.11 for editor scripts. It is separate from the uv Python and must stay so.

### 2.3 uv and Python — reinstall uv on its own

The `uv` found on PATH (`%LOCALAPPDATA%\hermes\bin\uv.exe`) belongs to another application, which may update or remove it. The `python` on PATH is that application's virtual environment. Install uv in its standard location so the project does not depend on that tool:

```powershell
winget install --id astral-sh.uv --source winget
# or Astral's installer:  powershell -ExecutionPolicy ByPass -c "irm https://astral.sh/uv/install.ps1 | iex"
```

Open a new terminal, then make sure the new uv comes first on PATH and Python 3.13 is present:

```powershell
(Get-Command uv).Source        # should be under %USERPROFILE%\.local\bin or the winget folder, not hermes
uv --version
uv python install 3.13
```

Agents never call `python` or `pip` directly (AGENTS.md §4). The project's Python dependencies (Rasterio with GDAL, pyproj, NumPy, Matplotlib, PyVista, pytest, ruff, pybind11) are installed by `uv sync` inside the project. Nothing is installed globally.

### 2.4 Git and Git LFS — installed

```powershell
git lfs install                                  # once per user
git config --global core.longpaths true           # works together with §3.1
git config --global core.autocrlf false           # line endings are set by .gitattributes (P0-A1)
git config --global user.name  "<your name>"
git config --global user.email "<your email>"
```

The GitHub CLI (`gh`) is installed. The remote is `Aiuj/free-flight-lab`. Agents do not push.

### 2.5 VR runtime and graphics driver — installed, check

- **Meta Horizon Link** is installed and is the active OpenXR runtime (`C:\Program Files\Oculus\Support\oculus-runtime\oculus_openxr_64.json`). In the Link app, under **Settings → General**, keep **OpenXR Runtime** set to Meta Horizon Link. Update the app and the headset firmware before the P0-G3 headset check, then record both versions in the report.
- **NVIDIA driver**: version 32.0.16.2147 is installed. Update it through the NVIDIA app if needed, and record the version in `docs/dependencies.md`. Do not change it during a measurement campaign.
- Connect the Quest 3 with a USB 3 Link cable for measurements. Air Link adds variable latency.

### 2.6 WindNinja 4.0.0 — admin, after P0-A2 accepts it

WindNinja is not available through winget.

1. Download the Windows installer of the [4.0.0 release](https://github.com/firelab/windninja/releases/tag/4.0.0) into `D:\windsim\data\installers\`.
2. Record its SHA-256 (`Get-FileHash <file> -Algorithm SHA256`) in `docs/dependencies.md` before running it.
3. Install under `C:\WindNinja\WindNinja-4.0.0`. From the repository root, run `. .\scripts\env.ps1` then `& $env:WINDSIM_WINDNINJA_CLI --version` and check for `4.0.0`. This command contacts `ninjastorm.firelab.org` and can still print the local version when the request fails.
4. For another installation, set `WINDSIM_WINDNINJA_CLI` to the full executable path before sourcing the script. The Python runner prioritizes an explicit CLI argument, then this variable, then PATH and known install folders.

### 2.7 Optional viewers for the owner

Agents inspect data from Python (PyVista, Matplotlib). These viewers are only for looking at results yourself:

```powershell
winget install --id Kitware.ParaView --source winget   # wind fields (VTK)
winget install --id OSGeo.QGIS --source winget          # terrain and tracks on a map
```

---

### 2.8 Inno Setup 6.7.3 — installed, needed for the Windows installer

Installs for the current account, without administrator rights (2026-12-28):

```powershell
winget install --id JRSoftware.InnoSetup -e --version 6.7.3
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" /?
```

## 3. Windows settings

### 3.1 Long paths — admin

```powershell
New-ItemProperty -Path "HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem" -Name LongPathsEnabled -Value 1 -PropertyType DWORD -Force
```

Restart Windows. Keep the repository at a short path such as `C:\Dev\free-flight-lab` anyway: some Unreal tools still fail on long paths.

### 3.2 Data folders and environment variables — admin

The application stays with the checkout on C:. Native builds go under `build\` and
`scripts/unreal.ps1 package` writes the runnable package to `build\packages\` by
default. Use `-ArchiveDir` to choose another destination. The larger D: drive
holds source datasets, regenerable caches and private pilot records.

```powershell
New-Item -ItemType Directory -Force D:\windsim\data, D:\windsim\cache, D:\windsim\private | Out-Null

# Restrict the private folder to your account and SYSTEM
icacls D:\windsim\private /inheritance:r /grant:r "${env:USERNAME}:(OI)(CI)F" "SYSTEM:(OI)(CI)F"

[Environment]::SetEnvironmentVariable("WINDSIM_DATA",    "D:\windsim\data",    "User")
[Environment]::SetEnvironmentVariable("WINDSIM_CACHE",   "D:\windsim\cache",   "User")
[Environment]::SetEnvironmentVariable("WINDSIM_PRIVATE", "D:\windsim\private", "User")
```

Open new terminals and restart the agent applications so they see the variables. `D:\windsim\private` holds IGC tracks, pilot notes and consent records (AGENTS.md §7). It is never inside the repository. Include it in your own backups.

### 3.3 Optional: faster builds

Microsoft Defender scans every file the compiler writes. Excluding build folders speeds up Unreal and C++ builds noticeably, but those folders are then not scanned. Decide for yourself. If you do it, exclude only build output, never downloads:

```powershell
Add-MpPreference -ExclusionPath "C:\Dev\free-flight-lab\build", "C:\Dev\free-flight-lab\unreal\WindSimUE\Intermediate", "D:\windsim\cache"
```

---

## 4. AI coding agents

| Agent | Installed at | Reads |
|---|---|---|
| Claude Code | `%USERPROFILE%\.local\bin\claude.exe` (also the VS Code extension) | `CLAUDE.md`, which imports `AGENTS.md` |
| Codex CLI | npm global (`codex`) | `AGENTS.md` |
| Antigravity IDE | `%LOCALAPPDATA%\Programs\Antigravity IDE` | `.agents/rules/project.md` (points to `AGENTS.md`) and `.agents/workflows/` |

All three must be started **from the repository folder**, so that they load the project instructions. Give each agent working in parallel its own Git worktree (AGENTS.md §8.2). Agents ask before running installers, so the admin steps in this document remain yours.

---

## 5. Verification

Run in a new, non-administrator PowerShell after the setup. Agents can run this too, and report the results in the P0-A2 dependency register.

```powershell
# Visual Studio and MSVC (expect 14.50.35723 or later)
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vs
Get-ChildItem "$vs\VC\Tools\MSVC" -Directory | Select-Object -ExpandProperty Name
Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\Include" -Directory | Select-Object -ExpandProperty Name   # expect 10.0.22621.0

# CMake, Ninja and clang-format inside the Visual Studio developer environment
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64"
cmake --version; ninja --version; clang-format --version; cl 2>&1 | Select-Object -First 1

# Unreal
Get-Content "C:\Program Files\Epic Games\UE_5.8\Engine\Build\Build.version"

# uv and Python
(Get-Command uv).Source; uv --version; uv python list --only-installed

# Git
git --version; git lfs version

# Windows settings and folders
(Get-ItemProperty "HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem").LongPathsEnabled   # expect 1
$env:WINDSIM_DATA; $env:WINDSIM_CACHE; $env:WINDSIM_PRIVATE

# OpenXR runtime
(Get-ItemProperty "HKLM:\SOFTWARE\Khronos\OpenXR\1").ActiveRuntime
```

When everything checks out, record the versions in `docs/dependencies.md` (task P0-A2) and mark prerequisite X0 as done in [p0-status.md](../implementation/paragliding/p0-status.md).
