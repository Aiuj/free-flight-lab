# AGENTS.md — Free Flight Lab

Instructions for AI coding agents (Claude Code, Codex, Antigravity) working in this repository. This file is the single source of truth: `CLAUDE.md` and `.agents/rules/` only point here. Update this file, not the pointers.

The project is developed by AI agents under one human owner. There is no other staff. The owner merges work, handles everything physical, legal or involving other people, and approves anything that installs software or leaves this machine.

---

## 1. Project in one paragraph

A PC and PCVR paragliding simulator (kitesurfing later) built on real sites and weather. A deterministic C++20 simulation library (`libwindsim`) runs headless, from Python tools and inside an Unreal Engine 5 host through a versioned C API. Read these before starting any task:

| Document | Why |
|---|---|
| [docs/design/general-design.md](docs/design/general-design.md) | Architecture, physics, sites, phases. The design wins over any guess |
| [docs/implementation/paragliding/README.md](docs/implementation/paragliding/README.md) | Stage plans and conventions |
| [docs/implementation/paragliding/p4-planfait-annecy.md](docs/implementation/paragliding/p4-planfait-annecy.md) | Current stage (P4): tasks and tests |
| [docs/implementation/paragliding/p4-status.md](docs/implementation/paragliding/p4-status.md) | Who is doing what, now, and the next step |
| [docs/setup/local-setup.md](docs/setup/local-setup.md) | Tools installed on this machine and how |
| [docs/player-guide.md](docs/player-guide.md), [docs/setup/building-from-source.md](docs/setup/building-from-source.md) | What players and contributors are told. Update them when a control, menu, option or build step changes |
| [docs/conventions.md](docs/conventions.md) | Frames, units, wind and time conventions |
| [docs/dependencies.md](docs/dependencies.md) | Approved dependencies and pinned versions |

---

## 2. This machine

| Item | Value |
|---|---|
| OS and shell | Windows 11 Pro, PowerShell 7. Git Bash is also available. Write scripts in PowerShell (`.ps1`) unless they are Python |
| CPU, RAM, GPU | AMD Ryzen 9 9950X (16 cores), 32 GB RAM, NVIDIA RTX 5080. An AMD integrated GPU and a "Meta Virtual Monitor" also appear as display adapters. Always target the RTX 5080 |
| Unreal Engine | 5.8.4, Epic launcher build, at `C:\Program Files\Epic Games\UE_5.8` |
| VR | Meta Quest 3 over Link. Active OpenXR runtime: `C:\Program Files\Oculus\Support\oculus-runtime\oculus_openxr_64.json` |
| Python | Managed by **uv** only (see §4) |
| C++ toolchain | Visual Studio 2026 Community with MSVC 14.50/14.52 and Windows SDK 10.0.22621 (installed & verified) |
| Git | Git for Windows with Git LFS, GitHub CLI `gh` |
| Disks | `C:` (repository, about 1.9 TB free), `D:` (about 4.9 TB free, for data and caches) |
| Locale | fr-FR. PowerShell prints numbers with a decimal comma and gives French error messages. Write files with invariant culture (decimal point) and never parse localized console output |
| Long paths | Windows long path support is **enabled** (`LongPathsEnabled=1`). Still keep paths short and do not nest Unreal projects deeply |

Data locations (environment variables, defaults in `scripts/env.ps1`):

| Variable | Default | Contents |
|---|---|---|
| `WINDSIM_DATA` | `D:\windsim\data` | Downloaded source data (DEM tiles, etc.) with checksums |
| `WINDSIM_CACHE` | `D:\windsim\cache` | Intermediate and regenerable outputs (WindNinja runs, resampled grids) |
| `WINDSIM_PRIVATE` | `D:\windsim\private` | **Private**: original IGC tracks, pilot notes, consent records. See §7 |

---

## 3. Repository layout and the dependency rule

```text
libwindsim/core      clock, ticks, RNG, units, frames, hashing, recording, session
libwindsim/world     site manifest, terrain, wind, atmosphere, WorldQuery
libwindsim/capi      versioned C API (windsim.h): the only thing Unreal sees
libwindsim/sports/paragliding        the paragliding module
libwindsim/sports/testing/drift_point  test-only fixture, never in production builds
apps/windsim-cli     headless runner
tools/               Python: site pipeline, IGC, WindNinja, analysis (uv project)
scenarios/ equipment/ tests/fixtures/ sites/
unreal/WindSimUE/    Unreal host project (internal name; players see Free Flight Lab, FreeFlightLab.exe, ADR-0035)
scripts/             PowerShell entry points (build, test, ci, unreal)
docs/                design, implementation plans, decisions, reports
```

**Dependency rule (§3.2 of the design).** `core` and `world` never include sport headers, Unreal headers or Python. Sports depend on `core` and `world` only and never on each other. Unreal code talks to the simulation only through `windsim.h`. CI enforces this; do not work around the check.

---

## 4. Python: uv only

- Never run bare `python`, `pip` or `py`. The `python` on PATH belongs to an unrelated tool's virtual environment.
- Use `uv run <cmd>` for everything: `uv run pytest`, `uv run python -m tools.igc ...`.
- Add dependencies with `uv add <pkg>` (or `uv add --dev`), only after they are approved in `docs/dependencies.md`. Commit `pyproject.toml` and `uv.lock` together.
- The Python version is pinned in `.python-version` (3.13 unless the dependency register says otherwise). uv already has it installed.
- Lint and format with `uv run ruff check` and `uv run ruff format`. Type-check new modules with the checker named in the dependency register.
- The pybind11 module (P0-B10) must be built against the same Python version as the uv environment.
- **Unreal's embedded Python is separate.** Editor scripts run by `UnrealEditor-Cmd.exe` use the Python bundled with the engine. They must not import packages from the uv environment.

---

## 5. C++ and CMake

- C++20, CMake with presets, Ninja generator, MSVC. Build only through the scripts below. They load the Visual Studio developer environment themselves, because each agent shell call starts with a fresh environment.
- Strict floating point in every configuration: `/fp:precise`, no fast-math, FMA contraction set explicitly. Determinism and replay hashes depend on it.
- Warnings are errors in CI. Format with `clang-format` from the Visual Studio installation, using the committed `.clang-format`.
- Use Eigen for linear algebra (once approved). No new third-party library without an entry in `docs/dependencies.md`.
- The CMake build must not depend on Unreal. Unreal consumes `libwindsim` as a prebuilt static library plus `windsim.h`.

### Entry points

| Command | Does |
|---|---|
| `scripts/build.ps1 [-Preset win-release]` | Configures and builds libwindsim, the CLI and tests |
| `scripts/test.ps1` | Runs `ctest` and `uv run pytest` |
| `scripts/ci.ps1` | The full local CI: format check, build of every preset, including the build without paragliding, dependency-rule check, C++ and Python tests, replay checks. **Run it before you report any task as done** |
| `scripts/unreal.ps1 build\|test\|package` | Unreal editor build, automation tests, packaged build (§6). `package -Standalone` makes the folder for testers. `generate-*` makes levels, pilots, clouds and the start map |

Do not create a different, competing script.

---

## 6. Unreal Engine 5.8

- The engine is a launcher build in `Program Files`. **Never modify engine files.** Plugins go in `unreal/WindSimUE/Plugins/`.
- Rendering constraints from the design (§3.1): no Lumen and no ray tracing in VR levels. Use OpenXR (Meta XR plugin only if the dependency register approves it).
- **Close the editor before building C++** from the command line. Live Coding and running editors lock the binaries. Check for a running `UnrealEditor` process and ask the owner before closing one you did not start.
- Only one agent builds, cooks or packages Unreal at a time (CPU and 32 GB RAM). Claim it in the status file of the current stage.
- `.uasset` and `.umap` files are binary. Do not edit them as text. Create or change content from C++, from config files or with editor Python scripts run through the commandlet. Commit them via Git LFS only.
- Never commit `Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/` or `.vs/`.

Commands behind `scripts/unreal.ps1`, for reference:

```powershell
$UE = "C:\Program Files\Epic Games\UE_5.8\Engine"
$P  = "$PWD\unreal\WindSimUE\WindSimUE.uproject"
# Build the editor target
& "$UE\Build\BatchFiles\Build.bat" WindSimUEEditor Win64 Development "-Project=$P" -WaitMutex
# Headless automation tests
& "$UE\Binaries\Win64\UnrealEditor-Cmd.exe" $P -ExecCmds="Automation RunTests WindSim; Quit" -unattended -nopause -nullrhi -nosound -log -TestExit="Automation Test Queue Empty"
# Package a Win64 build
& "$UE\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=$P" -platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive "-archivedirectory=$env:WINDSIM_CACHE\packages" -unattended -utf8output
```

### What an agent cannot verify

Agents cannot wear the headset, judge comfort or handling, or watch the screen during a flight. For these tasks, prepare everything (packaged build, test checklist, report template with fields to fill), stop, and hand over to the owner with exact steps. Logs can prove that an OpenXR session started. They cannot prove that tracking, comfort or visuals are right. Never mark such a check as *pass* yourself.

Performance numbers measured on the RTX 5080 do not show that the design target (RTX 4070/5070) is met. Label every timing report with the GPU it was measured on.

---

## 7. Data, privacy and the network

- **Private data** (IGC tracks, pilot identity, notes, consent) lives only in `%WINDSIM_PRIVATE%`. Read it locally when a task requires it. Never copy it into the repository, a commit, a report, a log that gets committed, an issue or any online service. Outputs derived from private tracks stay in `%WINDSIM_PRIVATE%` unless the owner says that a specific output may be committed.
- The repository contains only synthetic test fixtures for tracks.
- **Downloads**: only from sources listed in `docs/dependencies.md` or in a site pipeline manifest, and verify the checksums. Record new sources there first.
- **Nothing leaves this machine** without the owner's approval: no uploads, no pushes, no publishing, no API calls carrying project data. Network reads for documentation and approved downloads are fine.
- Respect licences (design §5.1 and §10). If the licence of a dataset or library is unclear, stop and ask. Ship generic wings, never commercial names.

---

## 8. Development process

### 8.1 Picking up work

1. Read the status file of the current stage (`p4-status.md`). Take the first task marked `todo` whose dependencies are `done`, unless the owner named a task.
2. Claim it: set it to `in progress`, with your agent name and the date, in a small separate commit or before you start editing.
3. Read the task in the stage plan, the design sections it cites and the decision records it touches. If the plan and the design disagree, or the task is unclear, ask the owner. Do not choose silently.

### 8.2 Doing the work

- Work in a Git worktree or branch named `<stage>/<task-id>-<short-name>`, for example `p4/B4-external-alpha`. Agents working in parallel must use separate worktrees.
- Write or update the tests first when the task has a "done when" test.
- Keep changes inside the task's scope. Write anything else you notice in the status file under *Follow-ups*.
- Anything you cannot run on this machine (headset, pilot, licence approval, installs) becomes a *human step* in the status file, with exact instructions.
- Use decision records in `docs/decisions/NNNN-title.md` for choices the plan lists, and for any choice that would be costly to reverse.

### 8.3 Finishing a task

A task is done only when all of these hold:

1. The task's "done when" test passes, and `scripts/ci.ps1` passes (or the specific failure is reported and the task stays `in progress`).
2. Code, tests and documentation are committed on the task branch. Commit messages start with the task ID: `P4-B4: check the standalone package`.
3. Reports and decision records the task produces exist, with the command that reproduces them, the build and the hardware.
4. The status file is updated to `review`, with a one-line summary and any human steps.

Report outcomes faithfully. Never claim a test passed without running it. Never weaken a test or tolerance to make it pass. Changing a tolerance requires a reviewed commit with the reason.

### 8.4 Review and merge

- Each change is reviewed by a **different agent** from the one that wrote it (for example Codex reviews Claude's work, or the reverse), against the task's "done when" test, the design, this file and the determinism rules. The reviewer writes findings in the status file or the pull request.
- **Only the owner merges into `main`.** Agents never push to a remote, force-push, rewrite published history or merge without the owner's explicit instruction.

---

## 9. Environment setup status (owner)

The full list of tools, with install commands and a verification script, is in [docs/setup/local-setup.md](docs/setup/local-setup.md). Steps marked *admin* there need administrator rights or the owner's decision. Agents may propose exact commands, but must not run installers without approval.

Verified installed on 2026-12-21: Visual Studio 2026 Community with MSVC 14.50/14.52 and Windows SDK 10.0.22621 (with CMake, Ninja, clang-format), Windows long paths (`LongPathsEnabled=1`), `D:\windsim\{data,cache,private}` + `WINDSIM_*` env vars, and WindNinja 4.0.0. CI is local only ([ADR-0007](docs/decisions/0007-local-ci-only.md)): `scripts/ci.ps1` on this machine is the CI.

If a tool is missing when a task needs it, stop, mark the task `blocked` in the status file with the missing item, and tell the owner which section of the setup document to follow.

---

## 10. Determinism rules (always)

- Fixed simulation ticks. `t = tick × dt`, never an accumulated float.
- No wall-clock time, thread timing, unordered container iteration order or uninitialized memory may influence simulation state.
- Random numbers only from the core's seeded, counter-based streams.
- Debug drawing, overlays, logging and rendering must never change the simulation. Replay hashes must be identical with them on and off.
- Physics never reads Unreal state. Unreal only reads snapshots.

## 11. Style

- Code, comments, documentation and commit messages in English.
- Texts of the game exist in French and English, side by side: `WsTr` and `WS_PRINTF` ([ADR-0029](docs/decisions/0029-french-and-english.md)). Never add one in a single language, store a translated text or test its words in game logic. No accents in the French ones.
- SI units internally. Name variables and fields with units when they are not SI or not obvious (`heading_deg`, `speed_kmh`).
- Never present a site, the air or the wing as reliable for real flying. Player-facing texts link to or repeat [DISCLAIMER.md](DISCLAIMER.md).
- Mark simulated values that are not validated against independent data as *estimate* wherever they appear (design §4.4).
