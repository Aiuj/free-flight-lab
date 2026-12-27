# P0 — Prove the Inputs at La Romanière: Implementation Plan

> Detailed plan for stage P0 of the [general design](../../design/general-design.md#p0--prove-the-inputs-at-la-romanière-34-weeks) (v0.8). P0 builds no game. It proves that the simulation core, a first flight model, the terrain, recorded tracks, the ridge wind field and the Unreal/OpenXR toolchain all work and can be reproduced, before P1 combines them into a desktop flight.

| | |
|---|---|
| Version | 0.2 — 2026-12-18 |
| Status | Draft, to be validated |
| Design reference | general-design.md v0.8: §3.2, §3.4, §4.1–4.4, §5.2, §5.4, §6.2, §9 (P0), §11, §12 |
| Execution | AI coding agents (Claude Code, Codex, Antigravity) on one Windows workstation, with one human owner. Rules in [AGENTS.md](../../../AGENTS.md) |
| Task board | [p0-status.md](p0-status.md) |

---

## 1. Goal and scope

### 1.1 What P0 must prove

| # | Question P0 answers | Design source | Evidence produced |
|---|---|---|---|
| Q1 | Can the core, world and session run a sport without any paragliding code? | §3.2 architecture test | Drift-point fixture passes reset, replay and rejection tests in a build without the paragliding module |
| Q2 | Does a rigid 6-DOF paraglider behave plausibly and replay exactly? | §4.1, §4.3, §9 P0 | Trim, sink, mirrored-turn, uniform-wind and replay tests in CI. Integration rate decision record |
| Q3 | Is the terrain correctly georeferenced? | §5.2, §5.4 | Heightmap of the ridge and landing field. Launch, landing and an IGC track align with known coordinates and elevations |
| Q4 | Can we import real tracks safely? | §5.4 | IGC importer tested on synthetic fixtures. At least one authorized flight plotted on the terrain |
| Q5 | Does WindNinja give usable ridge lift, at what cost? | §6.2 | Three solves, transect plots of vertical velocity, cost record, importer status |
| Q6 | Does the Unreal + OpenXR toolchain work on the target hardware? | §3.1, §3.4 | Packaged minimal UE 5.8 desktop scene. OpenXR session started on Quest 3 via Link. Compatibility record |

### 1.2 Out of scope for P0

- Rendering the simulation in Unreal, gamepad input, snapshot interpolation (P1).
- Canopy sections, lifting line, apparent mass, pilot–wing coupling, line elasticity (P1 increments, §4.1).
- Inflation, launch and ground handling (P2). P0 has only an airborne start and a touchdown event.
- Thermals, turbulence, gusts, a directional wind library, live weather (P3, P6).
- Comparing simulated flights with tracks. P0 only aligns tracks with the terrain. Comparison starts in P1/P3 on reserved days.
- Calibrating against a real wing. P0 uses one generic wing with parameters labelled *estimate*.
- Linux builds. The project builds and tests on this Windows workstation only (§2.3).

### 1.3 Exit criteria (from §9 P0)

P0 is complete when all of the following hold, each marked *pass*, *fail* or *pending evidence* in the exit report:

1. From a clean checkout, documented commands reproduce **the headless trace** (scripted glide, with replay check) and **the terrain plot** (heightmap with launch, landing and a track).
2. `scripts/ci.ps1` runs the architecture test, the 6-DOF test suite and the importer tests, and passes on the task branches before merge.
3. Timing is recorded: step time per integration rate, WindNinja solve cost, wind sampling latency, each labelled with the hardware.
4. The wind import status is recorded: the WindNinja importer works on real solves, **or** an explicitly synthetic ridge field is provided for P1, with measured-site validation kept pending.
5. Headset compatibility is recorded and **confirmed by the owner wearing the headset**: UE version, OpenXR runtime, GPU, driver, headset firmware, result.
6. The launch elevation discrepancy (FFVL 251 m, Syride 260 m) and both endpoints are checked against the terrain model, with the local pilot's confirmation or a recorded *pending*.
7. The P1 plan is re-estimated from measured P0 effort (agent sessions, elapsed time, owner hours).

---

## 2. Execution model

### 2.1 Who does what

| Executor | Code | Does |
|---|---|---|
| **Agent** | `A` | Writes code, tests, scripts, documents, reports and decision records. Runs builds, tests, data pipelines and WindNinja. Reviews other agents' work |
| **Agent, then owner** | `A→O` | The agent prepares everything (build, checklist, report template, map pack) and stops. The owner performs or confirms the step that needs a person: wearing the headset, meeting the pilot, logging in to a viewer, approving a licence |
| **Owner** | `O` | Installs software that needs administrator rights, contacts people, gives consent decisions, approves anything leaving the machine, merges to `main` |

Agents never mark an `A→O` or `O` step as *pass* themselves (AGENTS.md §6).

### 2.2 Workflow

The process is defined in [AGENTS.md §8](../../../AGENTS.md#8-development-process). In short:

1. An agent claims the next ready task in [p0-status.md](p0-status.md) and works on a branch or worktree `p0/<task-id>-<name>`.
2. The "done when" test of the task is written first, then the code. `scripts/ci.ps1` must pass.
3. A **different agent** reviews the change against the task, the design and AGENTS.md.
4. The owner merges.

Context does not carry over between agent sessions. Anything the next session needs goes into the repository: the status file, decision records, reports and code comments.

### 2.3 Workstation constraints

| Constraint | Effect on the plan |
|---|---|
| One Windows 11 workstation: Ryzen 9 9950X, 32 GB RAM, RTX 5080 | Windows/MSVC is the only build platform. Linux presets are dropped. A hosted CI runner is optional (decision 0007) |
| 32 GB RAM | At most three agents in parallel, in separate worktrees. Only one Unreal build, cook or package at a time. Limit parallel C++ compile jobs while Unreal builds |
| RTX 5080 is faster than the design target (RTX 4070/5070) | Frame times measured in P0 show compatibility, not that the target is met. Every timing report names the GPU. A lower-end GPU test is needed before P2 sign-off (risk in §11) |
| UE 5.8.4 is installed; Visual Studio, MSVC, the Windows SDK, CMake and Ninja are not | Prerequisite X0 blocks every C++ task (§2.4) |
| Python on PATH belongs to another tool | Python runs only through uv (AGENTS.md §4) |

### 2.4 Prerequisites and external dependencies

Start these on day 1. They are the likely cause of delay, because agents cannot do them alone.

| ID | Item | By | Blocks | If late |
|---|---|---|---|---|
| X0 | **Install the C++ toolchain** following [local-setup.md](../../setup/local-setup.md) §2.1 and §3.1: Visual Studio 2026 with MSVC 14.50 (build 35723 or later) and Windows SDK 10.0.22621, as read from UE 5.8.4's `Windows_SDK.json`, with bundled CMake, Ninja and clang-format. Enable long paths | O | A3 and every C++ and Unreal task | Python tasks (A5, E, F) proceed. C++ waits |
| X1 | **Local pilot**: confirm the Barres Rouges launch patch, landing field and landmarks (§12 step 1). The agent prepares a map pack from E2 | A→O | E3, F4 directions | Record *pending*. Provisional spawn at FFVL launch 1875 |
| X2 | **Authorized IGC flights**: at least one Syride and one XCTrack recording. A short descent and a ridge-soaring session on different days, plus a separate day reserved for evaluation (§5.4). Written consent stating permitted use, stored in `%WINDSIM_PRIVATE%` | O | E5, E6 | Importer tested on synthetic tracks only. Q4 *pending evidence* |
| X3 | **Headset session**: Quest 3 connected over Link, Meta Horizon Link software updated | O | G3 | Desktop packaging only. OpenXR result *pending* |
| X4 | **Hosted CI decision**: keep `scripts/ci.ps1` on this machine only, or add a hosted Windows runner later. Hosted CI means pushing code to a remote | O | — | Local CI only |
| X5 | **Private data folders** and environment variables: [local-setup.md](../../setup/local-setup.md) §3.2 | O | X2 | Do not accept tracks until it exists |
| X6 | **Licence review** of IGN RGE ALTI, FFVL site data, WindNinja and every P0 dependency. The agent drafts the findings in `docs/dependencies.md`, the owner approves | A→O | Committing derived data; adopting dependencies | Keep derived terrain out of the repository. Regenerate it locally from the pipeline |
| X7 | **Install WindNinja 4.0.0** after A2 accepts it: [local-setup.md](../../setup/local-setup.md) §2.6 | A→O | F1 | Use the F5 synthetic field |

---

## 3. Repository layout

The project folder is not yet a Git repository. P0-A1 creates it with this layout.

```text
wind-simulator/
  AGENTS.md  CLAUDE.md  .agents/rules/  .agents/workflows/   # agent instructions (exist already)
  CMakeLists.txt  CMakePresets.json  .clang-format
  pyproject.toml  uv.lock  .python-version                   # uv project for tools/
  scripts/                       # build.ps1, test.ps1, ci.ps1, unreal.ps1, env.ps1, dev-env.ps1
  cmake/                         # compiler flags, dependency pins, dependency-rule check
  libwindsim/
    core/  world/  capi/
    sports/paragliding/
    sports/testing/drift_point/  # test-only, never in production builds
  apps/windsim-cli/
  python/windsim/                # optional pybind11 bindings (P0-B10)
  tools/ site_pipeline/ igc/ windninja/ analysis/
  scenarios/  equipment/paragliding/
  tests/fixtures/                # synthetic IGC, a small synthetic site, small wind grids
  sites/romaniere-barres-rouges/ # generated by the pipeline; git-ignored until X6 approves committing it
  unreal/WindSimUE/              # P0: standalone smoke project
  docs/ design/ implementation/ decisions/ reports/
```

Large downloads and intermediate outputs live outside the repository in `%WINDSIM_DATA%` and `%WINDSIM_CACHE%` (AGENTS.md §2). CI tests use only `tests/fixtures/`, so they run on a clean checkout without downloads.

**Dependency rule, enforced in CI (§3.2).** `core` and `world` do not include `sports/`, Unreal or Python headers. `scripts/ci.ps1` builds them with `WINDSIM_WITH_PARAGLIDING=OFF` and fails if any file under `core/` or `world/` includes a sport header.

---

## 4. Workstreams and tasks

**Size** describes the agent effort: **S** = about one focused agent session; **M** = two or three sessions; **L** = four or more. **By** uses the codes of §2.1. Each task is done only when the AGENTS.md §8.3 definition of done holds and a second agent has reviewed it.

### A — Setup, dependencies and local CI

| ID | Task | Done when | Depends on | By | Size |
|---|---|---|---|---|---|
| A1 | Initialize Git, the layout of §3, `.gitignore` (private data, build outputs, Unreal `Binaries/Intermediate/Saved/DerivedDataCache`, generated sites), `.gitattributes` (line endings, Git LFS for `.uasset`, `.umap`, large binaries) | The repository has a first commit. Private and generated paths are ignored | — | A | S |
| A2 | **Dependency register** (`docs/dependencies.md`), applying the §3.4 process to each P0 candidate: Visual Studio/MSVC/Windows SDK (versions required by UE 5.8), CMake, Ninja, Eigen, a C++ test framework, a C++ JSON library, pybind11, uv, Python 3.13, Rasterio/GDAL, pyproj, NumPy, Matplotlib, PyVista or VTK, pytest, ruff, WindNinja 4.0.0, UE 5.8.4, the OpenXR plugin. Record version, source, release date, licence, maintenance evidence for releases over 12 months old, checksum, reproduction command and review date. Eigen 5.0.1 is over 12 months old and needs the maintenance check | Each dependency is *accepted* or *rejected* with reasons. The owner approves the licence findings (X6) | — | A→O | M |
| A3 | `scripts/dev-env.ps1` (loads the Visual Studio developer environment found by `vswhere`), `scripts/env.ps1` (data paths), CMake presets `win-debug`, `win-release` and `win-release-core` (paragliding off), all C++20 with Ninja, MSVC, `/W4 /WX`, `/fp:precise`, FMA contraction set explicitly and the same in every preset. `scripts/build.ps1` and `scripts/test.ps1` | `scripts/build.ps1` and `scripts/test.ps1` pass on an empty test, from a fresh PowerShell | A1, X0 | A | M |
| A4 | `scripts/ci.ps1`: format check (clang-format, ruff), all presets, dependency-rule check, C++ and Python tests, replay checks, artefacts (traces, plots) written to `%WINDSIM_CACHE%\ci\<commit>`. Optional: a hosted Windows workflow file, not enabled until X4 | A deliberate dependency-rule violation makes `ci.ps1` fail with a clear message | A3 | A | M |
| A5 | uv project: `.python-version` (3.13), `pyproject.toml`, `uv.lock`, a `tools` package with a smoke test. Check that the GDAL runtime loaded by Rasterio is the expected version on a georeferenced fixture (§3.4) | `uv sync` then `uv run pytest` pass from a fresh clone | A1, A2 | A | S |

### B — Core, session and replay

| ID | Task | Done when | Depends on | By | Size |
|---|---|---|---|---|---|
| B1 | **Conventions** (`docs/conventions.md`) and math types: frames, units, wind direction, time (§5.1) | Reviewed. Conversion functions pass round-trip tests | A3 | A | M |
| B2 | **Fixed-tick clock**: `uint64` tick index, `t = tick × dt` computed from the tick, never accumulated. A control timed at *t* applies from the first tick *k* with *k·dt ≥ t* | Unit tests at 500, 1,000 and 10,000 Hz map the same timed script consistently | B1 | A | S |
| B3 | **Deterministic RNG streams**: counter-based, keyed by (seed, stream ID), independent of sampling order (§6.4) | Two streams consumed in different interleavings give identical sequences | B1 | A | S |
| B4 | **Sport interface and registry** following the §3.2 session contract (§5.2) | The interface compiles in `core` with no sport. A dummy registration test passes | B1 | A | L |
| B5 | **Session and C API v0** (`windsim.h`): API version, create from a scenario, reset, step N ticks with tick-indexed commands, snapshot, events, destroy, structured errors. No C++ types cross the API | A C test program drives a session through the C API only | B4, C1 | A | M |
| B6 | **Recording, replay and state hashing** (§5.3), with clear rejection of mismatched sport ID, module major version, schema version, site or equipment hash | Record then replay gives identical hashes at every checkpoint. Each mismatch gives its own message naming the field, expected and found values | B5 | A | L |
| B7 | **Headless host scheduler**: simulated render loop at 72 Hz, 90 Hz and with stalls; whole ticks, bounded catch-up, overruns reported, step never changed (§4.3) | Hashes at equal ticks are identical in pure headless mode, at 72 Hz, at 90 Hz and with stalls | B6 | A | M |
| B8 | **CLI `windsim-cli`**: `run` (scenario → trace CSV + recording), `replay`, `verify`, `info` | The headless trace of exit criterion 1 is produced by one documented command | B6 | A | M |
| B9 | **Drift-point fixture** and architecture tests (§6.1) | All §6.1 tests pass in the `win-release-core` preset | B6, C3 | A | M |
| B10 | *Optional.* Minimal pybind11 module mirroring the C API, built against the uv Python | A Python test reproduces the CLI trace hash | B5, A5 | A | M |

### C — World services

| ID | Task | Done when | Depends on | By | Size |
|---|---|---|---|---|---|
| C1 | **Site manifest v0**: schema, loader, validation, layer discovery (§5.4). Missing layers reported by name | Valid and invalid fixtures load or fail with the expected message | B1 | A | M |
| C2 | **Terrain provider**: 16-bit height tiles with per-site scale and offset, height and normal queries, "outside data" flag (§5.2). Per-triangle interpolation with a fixed diagonal, so P1 can match the rendered surface | Analytic tests on a synthetic plane and cone. Continuous heights across a tile seam | C1 | A | M |
| C3 | **Wind providers** behind one `WindField` interface: *uniform*, *gridded* (terrain-following layers, trilinear), *synthetic ridge* (labelled synthetic). The vector is the velocity of the air in the world frame | Sampling tests on known fields. Query latency measured in a benchmark | C1, C2 | A | L |
| C4 | **Atmosphere**: ISA density by height with an optional temperature offset | Matches ISA table values at 0, 500, 1,000 and 3,000 m | B1 | A | S |

### D — Paragliding rigid 6-DOF module

| ID | Task | Done when | Depends on | By | Size |
|---|---|---|---|---|---|
| D1 | **Wing sheet schema v0** (§4.4 format) and the generic wing `generic-en-b-p0`, every performance value marked *estimate*. Derive model parameters from geometry | Schema validates. Derived parameters printed by `windsim-cli info` | B4 | A | M |
| D2 | **Command schema v0** and **snapshot payload v0** (§5.5) | Commands round-trip through a recording exactly | B6 | A | S |
| D3 | **Rigid-body dynamics and aerodynamic model** (§7) | Steady glide in still air within 30 s of an airborne start | B4, C3, C4, D1 | A | L |
| D4 | **Integrators**: RK4 and semi-implicit Euler, selected in the scenario. Quaternion normalized after each step | Analytic tests of §6.2 pass for both | D3 | A | M |
| D5 | **Airborne start** and **touchdown event** (run stops at touchdown in P0) | A glide into the landing field emits one touchdown event at the correct terrain height | D3, C2 | A | S |
| D6 | **Test suite** of §6.2 | All tests pass in `scripts/ci.ps1` | D4, D5, B7 | A | L |
| D7 | **Integration rate study** (§8) | Decision record 0001 with measured errors and p99 step times on this workstation | D6 | A | M |

### E — Terrain and tracks pipeline (Python, uv)

| ID | Task | Done when | Depends on | By | Size |
|---|---|---|---|---|---|
| E1 | **Terrain acquisition** into `%WINDSIM_DATA%`: IGN RGE ALTI 1 m tiles covering about 6 × 6 km around launch 1875 and landing 1876 (Bouches-du-Rhône). Record edition, acquisition date, licence and SHA-256 of each file (§5.2) | The script downloads, or verifies existing downloads, against a committed manifest of expected checksums | A5, X6 | A | M |
| E2 | **Resampling to the site frame**: Lambert-93 (EPSG:2154) with NGF-IGN69 heights (EPSG:5720) → local site frame (§5.1), grid aligned with local north, written as 16-bit tiles plus a manifest into `sites/romaniere-barres-rouges/`. Also a 10–30 m GeoTIFF for WindNinja in `%WINDSIM_CACHE%`. A small synthetic site in `tests/fixtures/` for CI | Points sampled from the source grid round-trip within 0.1 m horizontally and within the 16-bit step vertically | E1, C1 | A | M |
| E3 | **Endpoint check**: sample the terrain at FFVL launch 1875 (43.7021, 4.9854, 251 m) and landing 1876 (43.6958, 4.9867, 109 m); report terrain heights and the height range around the launch; compare with FFVL 251 m and Syride 260 m. Produce a printable map pack (hillshade, orthophoto if licensed, candidate launch patch) for the pilot meeting. The owner records the pilot's confirmation, the agreed launch patch and the usual wind directions | `docs/reports/p0/site-endpoints.md` with both readings and sources, terrain values, and the pilot's answers or *pending* | E2, X1 | A→O | S |
| E4 | **IGC parser and validation** (§6.3) with synthetic fixtures | Every fixture case gives the expected flags | A5 | A | L |
| E5 | **Tracks in the site frame**: read originals from `%WINDSIM_PRIVATE%`, convert fixes, handle altitude channels (§6.3), plot the track over a hillshade and the height profile above terrain. Match launch and landing by position and height; the owner confirms with the pilot. Plots with real tracks are written to `%WINDSIM_PRIVATE%\reports`, not the repository | The terrain plot of exit criterion 1 is produced by one documented command (with a synthetic track in CI). Height above terrain is about zero at take-off and touchdown, or the offset is explained | E2, E4, X2 | A→O | M |
| E6 | **Check against original viewers**: the agent prepares a sheet with time, both altitudes and position at three or more distinctive fixes per flight. The owner compares them in Syride, XCTrack or XContest, which need the pilot's account | Differences recorded in the private tracks report. A summary without track data goes in `docs/reports/p0/tracks.md` | E5 | A→O | S |

### F — Ridge wind experiment

| ID | Task | Done when | Depends on | By | Size |
|---|---|---|---|---|---|
| F1 | Run WindNinja 4.0.0 (X7) from its CLI on the E2 GeoTIFF with the mass-and-momentum solver, driven by a script in `tools/windninja/`; outputs in `%WINDSIM_CACHE%` | One case completes. Script, configuration and log summary are committed | A2, E2, X7 | A | M |
| F2 | **Inspect the output before writing the importer** (§6.2) with PyVista or VTK from the uv environment: render slices and print the mesh extents, axes, heights and vertical velocity; compare with a second output format of the same case. The 4.0.0 CLI documents that momentum VTK output uses the mass-solver mesh. ParaView is optional, for the owner | A note with images describing the mesh, axes and height reference the importer must assume | F1 | A | M |
| F3 | **Importer**: VTK → gridded wind file in the site frame (§5.6) | Round-trip test on a synthetic VTK. Imported values match direct VTK reads at sampled points | F2, C3 | A | M |
| F4 | **Three solves and transects** (§6.4), directions from E3 | `docs/reports/p0/ridge-wind.md` with plots, interpolation errors and cost | F3, E3 | A | M |
| F5 | **Synthetic ridge field** aligned with the real crest, labelled *synthetic* everywhere. Built even if F1–F4 succeed, as the P1 regression baseline | Loads through C3. Lift positive on the windward slope | C3 | A | S |

### G — Unreal Engine and OpenXR smoke test

Independent of libwindsim, as in §9 P0.

| ID | Task | Done when | Depends on | By | Size |
|---|---|---|---|---|---|
| G1 | Create the C++ project `unreal/WindSimUE` without the editor UI: `.uproject`, `Source/` with game and editor targets and one module, config files. Build it with `Build.bat` through `scripts/unreal.ps1 build` | The editor target builds from the command line | X0, A1 | A | M |
| G2 | Minimal level created by a committed editor Python script run through the commandlet (not by hand): sky atmosphere, directional light, a flat test landscape, no Lumen, no ray tracing (§3.1). Enable the OpenXR plugin in the project. Package a Win64 Development build with `scripts/unreal.ps1 package`. Add one automation test that loads the level | The packaged build starts on the desktop. The automation test passes headless | G1 | A | M |
| G3 | **Headset check**. The agent writes a checklist and a report template, launches the packaged build in VR mode and confirms from the log that the Meta OpenXR runtime was selected and a session started. The owner puts on the headset and checks head tracking, controller poses, recentering, and notes the engine frame time for forward and deferred rendering in the empty scene | `docs/reports/p0/headset-compatibility.md` records UE version, OpenXR runtime and version, GPU, driver, headset firmware, connection, the log evidence and the owner's result | G2, X3 | A→O | M |
| G4 | *Optional.* Link a stub `libwindsim` static library into the UE module and log `ws_api_version()` at startup | The version appears in the packaged build's log | G1, B5 | A | S |

### H — Exit

| ID | Task | Done when | Depends on | By | Size |
|---|---|---|---|---|---|
| H1 | **Clean checkout test**: a new agent session, with no previous context, clones the repository into a fresh folder and follows the README only to reproduce the headless trace and the terrain plot (the terrain from `%WINDSIM_DATA%` downloads) | Done by a different agent from the one that wrote the README. Every gap found is fixed | All | A | S |
| H2 | **Exit report and P1 re-estimate**: status of each §1.3 criterion; measured effort per workstream (agent sessions, elapsed days, owner hours) compared with this plan; open risks; revised P1 plan outline | The owner approves the report. The P1 plan is started | H1 | A→O | M |

---

## 5. Interfaces and formats

Proposals to settle first. Freeze §5.1–5.2 (task B1 and the start of B4) before parallel work on C, D and E begins, so that agents in different worktrees code against the same interfaces.

### 5.1 Conventions (B1)

| Topic | Convention |
|---|---|
| Units | SI everywhere internally (m, s, kg, rad). Degrees and km/h only at the input and display boundaries |
| World frame | Local site frame: **x east, y north, z up**, metres. Horizontal coordinates come from a local Transverse Mercator projection centred on the site origin, so grid north equals true north at the origin. **z is orthometric height** in the site's vertical datum (NGF-IGN69 in France), not height above a tangent plane. A true tangent plane drops 0.7 m at 3 km and about 18 m at 15 km (d²/2R), which would be visible at Planfait. Physics treats this frame as flat, with constant gravity |
| Body frame | Paraglider body frame: x forward, y right, z down (aerospace FRD). Conversions to and from the world frame are explicit and tested |
| Wind | Stored as the **velocity of the air** (the direction it blows towards). A meteorological "from" direction appears only in scenario files and on screen. A wind from the north has a negative y component |
| Unreal boundary (P1) | Unreal uses centimetres and a left-handed frame. Proposed mapping: X = 100·x (east), Y = −100·y (south), Z = 100·z (up), the East-South-Up convention of Cesium for Unreal. Large-world origin rebasing is handled in the Unreal host only |
| Time | Tick index `uint64`. Simulation time `t = tick × dt`. Timed controls map to ticks with the B2 rule |
| Text files | UTF-8, decimal point, invariant culture, whatever the Windows locale (AGENTS.md §2) |

### 5.2 Sport interface (B4)

Illustrative C++. Names change during implementation, but the responsibilities stay as in §3.2.

```cpp
namespace windsim {

struct SportDescriptor {
    std::string_view sport_id;              // "paragliding", "test.drift_point"
    SemVer module_version;
    SchemaVersions schemas;                 // equipment, command, snapshot
    std::span<const LayerId> required_layers;   // e.g. {"terrain", "wind.mean"}
    std::span<const StartMode> start_modes;     // P0: {"airborne"}
};

class Sport {                               // one instance per session
public:
    virtual ~Sport() = default;
    virtual const SportDescriptor& describe() const = 0;
    virtual ValidationResult validate(const Scenario&, const WorldCapabilities&) const = 0;
    virtual void create(const Scenario&, const WorldQuery&, const SeedSet&) = 0;
    virtual void reset() = 0;               // restore initial conditions, no site reload
    virtual void step(Tick, CommandView, const WorldQuery&, EventSink&) = 0;
    virtual void snapshot(SnapshotWriter&) const = 0;   // common pose + versioned payload
    virtual void hash_state(StateHasher&) const = 0;    // canonical byte order
};

class WorldQuery {                          // read-only, time-dependent
public:
    virtual TerrainSample terrain(Vec2 xy) const = 0;            // height, normal, in_bounds
    virtual Vec3 wind(Vec3 position, SimTime t) const = 0;      // air velocity, m/s
    virtual AirState air(Vec3 position, SimTime t) const = 0;   // density, temperature
    virtual bool has_layer(LayerId) const = 0;
};

}  // namespace windsim
```

The C API (`windsim.h`, B5) wraps the session with opaque handles: `ws_api_version`, `ws_session_create`, `ws_session_reset`, `ws_session_step`, `ws_session_snapshot`, `ws_session_poll_events`, `ws_session_destroy`, `ws_last_error`. Commands cross the API as `(sport_id, schema_version, bytes)`. The API version is checked before anything else.

### 5.3 Recording and state hash (B6)

- **Format v0**: JSON Lines. Line 1 is the header; then one line for each tick where the commands change; a state-hash checkpoint every 1,000 ticks and at the end.
- **Header**: format version; build ID (commit, compiler, flags hash) and platform; sport ID, module version and schema versions; tick rate and integrator; seeds; site ID and manifest SHA-256; equipment SHA-256; wind case ID and SHA-256; atmosphere settings; initial state.
- **Commands are quantized** to integers when the input is mapped to commands (for example brake travel in units of 1/10,000), before recording. Recordings are then exact.
- **State hash**: 64-bit FNV-1a over a canonical little-endian serialization of the tick, sport state and RNG counters, written in-house. Hashes are only expected to match on the same build and platform (§1.2 of the design). A replay on a different build gives a warning, and the hash comparison is reported as informative.
- **Rejected with a clear message**: different sport ID, module major version or schema version without a migration; site or equipment hash mismatch; unknown format version.

### 5.4 Site manifest v0 (C1, E2)

```json
{
  "schema_version": 0,
  "id": "romaniere-barres-rouges",
  "version": "0.1.0",
  "origin": { "lat_deg": 0.0, "lon_deg": 0.0, "height_m": 0.0 },
  "frame": {
    "horizontal": "+proj=tmerc +lat_0=<origin> +lon_0=<origin> +k=1 +x_0=0 +y_0=0 +ellps=GRS80 +units=m",
    "vertical_datum": "EPSG:5720 (NGF-IGN69)",
    "axes": "x east, y north, z up", "units": "m"
  },
  "bounds_m": { "x_min": -3000, "x_max": 3000, "y_min": -3000, "y_max": 3000 },
  "layers": {
    "terrain": {
      "format": "heightmap-u16-tiles", "cell_size_m": 1.0,
      "height_scale_m": 0.01, "height_offset_m": 0.0,
      "row_order": "north-to-south", "triangle_diagonal": "nw-se",
      "tiles": [ { "file": "terrain/t_0_0.r16", "sha256": "…" } ],
      "sources": [ { "dataset": "IGN RGE ALTI 1 m", "edition": "…", "acquired": "…",
                     "licence": "…", "files": [ { "name": "…", "sha256": "…" } ] } ],
      "resampling": "bilinear from EPSG:2154, tool versions …"
    },
    "wind.mean": {
      "cases": [ { "id": "…", "from_deg": 0, "speed_ms": 0, "ref_height_agl_m": 10,
                   "stability": "neutral", "generator": "WindNinja 4.0.0 momentum | synthetic",
                   "file": "wind/….wsgrid", "sha256": "…" } ]
    }
  },
  "sports": { "paragliding": "sports/paragliding/overlay.json" }
}
```

A 0.01 m height step covers 0–655 m, enough for La Romanière. Planfait will need about 0.05 m (0–3,276 m), so the step is a per-site value.

The **paragliding overlay** lists the launch and landing with their sources: FFVL 1875 at 43.7021, 4.9854, 251 m; Syride 260 m kept as a second reading; FFVL 1876 at 43.6958, 4.9867, 109 m. It adds the launch patch polygon once E3 confirms it, and the start modes (P0: airborne only). Records 432 and 1159 are excluded (§5.1 of the design).

### 5.5 Paragliding command and snapshot schemas v0 (D2)

| Command | Range | Quantization |
|---|---|---|
| `brake_left`, `brake_right` | 0 (hands up) to 1 (full travel) | 1/10,000 |
| `weight_shift` | −1 (full left) to +1 (full right) | 1/10,000 |
| `speed_bar` | 0 to 1 | 1/10,000 |

Riser commands for inflation come in P2 with a new command schema version.

**Snapshot v0**: common part (tick, position, attitude quaternion, velocity, angular velocity); paragliding payload (airspeed, angle of attack, sideslip, vertical speed, smoothed control positions, local wind at the canopy, touchdown flag).

### 5.6 Gridded wind file v0 (C3, F3)

A JSON sidecar (case metadata, grid origin, spacing, terrain-following layer heights above ground, units, generator and version) and a little-endian `float32` binary of (u, v, w) per node. Proposed layers above ground: 5, 10, 20, 30, 50, 75, 100, 150, 200, 300, 500 and 800 m, at 25–50 m horizontal spacing (§6.2). A sample computes its height above the C2 terrain, then interpolates trilinearly. On steep slopes, horizontal interpolation along terrain-following layers mixes different absolute heights: record this limitation and measure it in the F4 transects. Compression waits until the library grows (P3).

---

## 6. Test plan

Every test below runs from `scripts/ci.ps1` on fixtures in the repository, unless marked otherwise. Tolerances are written in the test files before the first run and changed only by a reviewed commit with the reason (AGENTS.md §8.3).

### 6.1 Architecture test (B9) — §3.2

The drift point is a test-only sport (`test.drift_point`): its state is a position; its command uses a different schema (`gain`, `nudge_east`, `nudge_north`); it moves with `velocity = gain × wind(position, t) + nudge`; it requires only the `wind.mean` layer.

| Test | Expected result |
|---|---|
| Build `core`, `world` and the drift point with the `win-release-core` preset | Builds and links. No wing, harness or launch data is read |
| Run in uniform wind | Position matches the analytic result |
| Reset after N ticks | State hash equals the hash right after creation |
| Record and replay | Identical hashes at every checkpoint |
| Scenario on a site without `wind.mean` | Rejected before spawning, naming the missing layer |
| Replay a drift-point recording in a paragliding session, and the reverse | Rejected, naming the sport ID |
| Replay with a changed command schema version | Rejected, naming the schema and both versions |
| Production preset | Builds with `WINDSIM_WITH_TEST_SPORTS=OFF` contain no fixture symbols (checked with `dumpbin`) |

### 6.2 Paragliding 6-DOF tests (D4, D6)

| Test | Scenario | Pass condition |
|---|---|---|
| Free fall | Aerodynamics off | Position and velocity match the analytic projectile solution |
| Torque-free rotation | Gravity and aerodynamics off, spin about a non-principal axis | Angular momentum and rotational energy conserved within tolerance. Quaternion norm stays at 1 |
| Steady trim glide | Still air, hands up, airborne start, 120 s | Speed and sink settle. Values reported and compared with the *estimate* band of the generic wing, labelled as estimates, not validation |
| Polar sweep | Symmetric brake 0 → 1 and speed bar 0 → 1 in held steps | Polar table and plot. Brake lowers airspeed until near stall; bar raises airspeed and sink. Best glide and minimum sink reported as *estimate* |
| Mirrored turns | 50 % left brake vs 50 % right brake, 20 s | x, z and speed equal, y opposite, within tolerance |
| Mirrored weight shift | Full left vs full right | Same mirror condition |
| Uniform wind invariance | 5 m/s wind from several directions vs still air, same commands | Trajectory in wind = still-air trajectory + wind × t, within tolerance |
| Replay | Every scenario above | Identical hashes on replay, and with host rates of 72 Hz, 90 Hz and stalled frames (B7) |
| Touchdown | Glide over the synthetic fixture site in CI; over the real terrain from launch towards landing 1876 as a local check | One touchdown event; height above terrain at the event within one tick of travel |
| Ridge pass *(stretch, for P1)* | The same scripted pass in the F4 or F5 field and in uniform wind | Height difference reported. P1 makes it an exit test |

### 6.3 IGC importer tests (E4, E5)

The importer reads A, H, I and B records: UTC fix time, validity flag (A or V), latitude and longitude, pressure altitude and GNSS altitude as **separate channels**, and extensions declared in the I record. Synthetic fixtures in `tests/fixtures/igc/` cover:

- a valid short descent and a valid soaring session;
- fixes flagged V, a gap (no fixes for more than N seconds), and a position jump (implied ground speed above a set limit);
- a flight across UTC midnight;
- pressure altitude missing or zero, and GNSS altitude missing;
- the same flight recorded by two devices with a time offset, grouped as one flight (§5.4 step 2);
- malformed lines and a wrong security line, giving a warning, not a crash.

**Altitude handling** is documented and tested. IGC pressure altitude refers to the ISA standard pressure of 1013.25 hPa and must be corrected, for example from the known landing elevation, before comparison with terrain. The GNSS altitude reference (ellipsoid or geoid) varies between devices. The geoid–ellipsoid separation in Provence is about 50 m, so the reference is confirmed for each device against the known take-off height. All corrections are listed in the tracks report.

**Privacy** (AGENTS.md §7): originals and pilot details stay in `%WINDSIM_PRIVATE%`; the repository holds only synthetic fixtures; plots of real tracks stay private unless the owner, with the pilot's written agreement, allows a specific one. Flights are assigned to *calibration* or *evaluation* in a private list before analysis, and the evaluation day is not opened in P0.

### 6.4 Ridge wind analysis (F4)

- **Cases**: the pilot's usual flyable direction for this ridge and the next direction on a 22.5° grid (the 16-direction step of §6.2), plus the midpoint direction as held-out check. One speed (suggested 6 m/s at 10 m above ground, to confirm with the pilot in E3) and neutral stability.
- **Transects**: three lines perpendicular to the crest near the launch, crossing the windward slope, the crest and the lee side. Sample w and horizontal speed at 20, 50 and 100 m above ground.
- **Interpolation check**: blend the two adjacent solves 50/50 and compare with the midpoint solve: RMSE of w, maximum |error|, sign agreement of w where |w| > 0.3 m/s. Write the thresholds into the report **before** running the midpoint solve. Suggested: sign agreement ≥ 95 %, RMSE of w ≤ 0.3 m/s.
- **Cost**: wall time, thread count, CPU-hours, peak memory (32 GB available), output size, imported size, C3 sampling latency. Scale them to the 128–288 solves of the §6.2 scaling decision.
- **Checks**: vertical velocity positive on the windward slope; importer and direct VTK reads agree at sampled points; domain edges far enough from the ridge not to affect the transects.

---

## 7. Paraglider model for P0 (D3)

A model that is simple, symmetric and deterministic, and that already turns, so the §6.2 tests make sense. It is not yet realistic. §4.1 additions come in P1, one measured step at a time.

**State**: position and velocity in the world frame; attitude quaternion; body angular velocity; first-order smoothed control positions (time constant about 0.2 s, with a travel-rate limit). 17 values.

**Mass**: pilot and harness (default 85 kg, a scenario value) as a point at the harness; wing mass spread over the canopy arc. Composite CG and inertia recomputed when weight shift moves the pilot point.

**Forces and moments**, each at its own point, summed about the CG:

- **Gravity** at the CG.
- **Canopy as two half-wing panels** at ±¼ of the projected span, on the arc above the CG (height from the line lengths), each tilted by the arc anhedral. Each panel uses its own airflow: body velocity + ω × r − wind sampled at the panel. This gives roll damping and the wind gradient across the span. Lift linear in angle of attack and brake deflection, with a smooth decrease past the stall angle; drag = profile + induced (k·CL²) + brake drag. Asymmetric brake creates the yaw and roll moments of a turn.
- **Lines and pilot drag** as CdA terms at the line midpoint and at the pilot.
- **Speed bar** lowers the canopy rigging angle by up to a few degrees.
- **Weight shift** moves the pilot point sideways (up to about ±0.15 m), moving the CG. Arc deformation waits for P1.

**Parameters** come from the generic wing sheet (D1). Aerodynamic coefficients start from textbook values for a ram-air wing of that aspect ratio and are tuned until the trim glide falls in the sheet's *estimate* band. Every tuned value is labelled *estimate*. Fitting to independent observations is §4.4 work, from P1 at the earliest.

**Not in P0**: 12–24 canopy sections with a brake distribution law; lifting line; apparent mass; pilot–wing joint (8–9 DOF); line elasticity and loads; ground contact response.

---

## 8. Integration rate study (D7) — §4.3

1. **Scenarios**: trim glide, mirrored turns, a brake input sequence, and a touchdown, each with the same timed controls, in the gridded or synthetic ridge field so that wind sampling is part of the cost.
2. **Reference**: RK4 at 10,000 Hz, offline.
3. **Candidates**: RK4 at 500 Hz and 1,000 Hz; semi-implicit Euler at 1,000 Hz.
4. **Accuracy** against the reference: maximum and final position difference over 120 s, heading difference, mean sink difference, touchdown tick difference.
5. **Cost**: p50 and p99 step time over at least 100,000 steps, release build, single thread, on this workstation, with no other agent building at the time. At 1,000 Hz the budget is 1 ms per tick. Flag any p99 above 20 % of the budget, because P1 adds sections and apparent mass, and because the Ryzen 9 9950X is faster than many player machines.
6. **Decision record** `docs/decisions/0001-simulation-rate-and-integrator.md`: thresholds written before the runs, results, chosen rate and integrator, and the rule that each P1 model addition reruns the study. Peak line loads and contact stability are *not measurable* in P0.

---

## 9. Order of work

Calendar time now depends on how fast the owner can review and merge, and on the external items X0–X7, more than on coding. The design's 3–4 week target for P0 remains the goal. H2 measures the real figure.

### 9.1 Sequence

Up to three agents work in parallel lanes, each in its own worktree. A lane picks the next ready task in its column; any free agent can take any lane.

| Phase | Lane 1 — simulation | Lane 2 — data and aerology | Lane 3 — platform |
|---|---|---|---|
| Start (day 1) | — | A2 dependency register (drafts X6 for the owner) | A1 repository; X0 install command for the owner |
| Foundations | B1 conventions, then freeze §5.1–5.2; B2, B3 | A5 uv project; E1 terrain; E4 IGC parser | A3 scripts and presets (after X0); A4 local CI |
| Core | B4, B5, B6 | C1, C2, C4; E2 resampling; E3 map pack | G1, G2 Unreal project and package; B7 scheduler; B8 CLI |
| Model | D1, D2, D3, D4, D5 | C3 wind providers; F1, F2 WindNinja; F5 synthetic field | B9 architecture test; G3 headset preparation; G4 |
| Evidence | D6 tests; D7 rate study | F3 importer; F4 transects; E5, E6 tracks | Cross-reviews; H1 clean checkout |
| Exit | — | — | H2 exit report |

**Critical path**: X0 → A3 → B1 → B4 → B5 → B6 → D3 → D6 → D7 → H1 → H2. Lane 2 can do all its Python work before X0 is done.

### 9.2 Owner time

| Activity | Estimate |
|---|---|
| X0 toolchain install, X5 folders, X7 WindNinja install | 2–4 h |
| X6 licence and dependency approvals | 2–3 h |
| X1 pilot meeting and E3 answers | Half a day |
| X2 collecting tracks and consent | 1–2 h |
| G3 headset check | 1–2 h |
| E6 viewer comparison | 1 h |
| Reading reviews and merging, about 45 tasks | 15–25 h |
| H2 exit report approval | 1 h |

### 9.3 If something blocks

Apply these cuts in order and record each as *pending* in the exit report:

1. X3 or the headset is unavailable: finish G1–G2, keep G3 *pending*, and do it at the start of P1.
2. X7 or WindNinja fails: keep F1–F2 notes, use the F5 synthetic field for P1, keep Q5 *pending*.
3. X2 is late: test the importer on synthetic tracks, keep Q4 *pending*.
4. Owner review becomes the bottleneck: merge small related tasks in one review (for example B2 + B3, C4 + D2).

Do not cut B6, B9 or D6. Replay and the dependency boundary are much more expensive to add later.

---

## 10. Decisions P0 must record

| # | Decision | Task | Basis |
|---|---|---|---|
| 0001 | Simulation rate and integrator | D7 | Convergence and timing study (§8) |
| 0002 | Recording format v0 and state hash | B6 | Simplicity now; revisit size in P1 |
| 0003 | Site frame and vertical datum handling | B1, E2 | §5.1; round-trip test results |
| 0004 | Wind grid layout (terrain-following layers, spacing) | F3 | F4 transect errors and file sizes |
| 0005 | Each P0 dependency: accepted with pinned version, or rejected | A2 | §3.4 process, owner approval |
| 0006 | Forward vs deferred rendering: first observation only, final decision in P2 | G3 | Empty-scene frame times on the RTX 5080 |
| 0007 | Local CI only, or an added hosted Windows runner | A4, X4 | Owner decision |

---

## 11. P0 risks

| Risk | Effect | Mitigation |
|---|---|---|
| Toolchain not installed (X0) | Every C++ and Unreal task waits | Raise on day 1. Lane 2 Python work proceeds meanwhile |
| An agent marks an unverified check as passed, or loosens a tolerance to make a test pass | False evidence reaches the exit report | AGENTS.md §6 and §8.3; cross-agent review; tolerances changed only in a reviewed commit with the reason; `A→O` steps signed by the owner |
| Agents in parallel edit the same files or interfaces | Merge conflicts, inconsistent interfaces | Separate worktrees; claim tasks in the status file; freeze §5.1–5.2 before parallel C, D and E work |
| Agent sessions lose context | Repeated or contradictory work | Status file, decision records and reports are the memory; each task starts by reading them |
| An agent assumes an API or tool version that does not exist | Broken builds, wrong instructions | Only versions in `docs/dependencies.md`; every claim checked by running it |
| Unreal binary assets cannot be edited as text | Agents cannot build levels by hand | Levels and content generated by committed editor Python scripts or C++ (G2) |
| 32 GB RAM shared by agents, Unreal and WindNinja | Out-of-memory failures, noisy timings | One heavy job at a time; timing runs only with no other build running |
| RTX 5080 results taken as proof of the 4070/5070 target | VR performance overestimated | Every timing report names the GPU. Test on a target-class GPU before P2 sign-off |
| Pilot or tracks arrive late (X1, X2) | Q3/Q4 stay *pending* | Ask on day 1. Synthetic tracks. Provisional spawn at FFVL 1875 |
| WindNinja output axes or heights misread | Wrong lift sign or position in all later work | F2 inspection before the importer; transect sign checks |
| Floating-point differences between configurations | Replay hashes differ | Strict flags in every preset; hashes compared within one build; replay checked in the Release configuration |
| Altitude references confused (NGF-IGN69, ellipsoid, ISA pressure altitude) | Tracks float about 50 m off the terrain | Separate channels; per-device check against take-off height; corrections listed |
| Private track data committed or uploaded by an agent | Privacy breach | Data outside the repository in `%WINDSIM_PRIVATE%`; `.gitignore`; AGENTS.md §7; review checks for it |
| Licences forbid committing derived terrain | Clean checkout cannot use committed data | Pipeline regenerates the site from verified downloads (E1) |

---

## 12. Outputs of P0

| Output | Location |
|---|---|
| libwindsim core, world, C API, paragliding v0, drift-point fixture | `libwindsim/` |
| `windsim-cli` | `apps/windsim-cli/` |
| Build, test, CI and Unreal scripts | `scripts/` |
| uv project for the Python tools | `pyproject.toml`, `uv.lock`, `tools/` |
| Site package v0 for La Romanière | `sites/romaniere-barres-rouges/` (committed only if X6 allows) |
| Generic wing sheet v0 | `equipment/paragliding/generic-en-b-p0.json` |
| Scenarios | `scenarios/` |
| Dependency register, conventions | `docs/dependencies.md`, `docs/conventions.md` |
| Decision records 0001–0007 | `docs/decisions/` |
| Reports: site endpoints, tracks summary, ridge wind, integration rate, headset compatibility, P0 exit | `docs/reports/p0/` |
| Private outputs: track plots, viewer comparison, consent | `%WINDSIM_PRIVATE%` |
| Unreal project with level-generation script and automation test | `unreal/WindSimUE/` |

---

## 13. Questions for the owner before starting

1. **Toolchain (X0)**: is Visual Studio Community allowed under its licence terms for your organization, or is Professional needed ([local-setup.md](../../setup/local-setup.md) §2.1)?
2. **Pilot and tracks (X1, X2)**: who is the contact, and when can the meeting and the track collection happen?
3. **Hosted CI (X4)**: keep CI local only, or add a hosted Windows runner later (which means pushing the code to a remote)?
4. **Remote repository**: should the project have a private remote (for example GitHub) for backup, with pushes only on your instruction?
5. **Target-class GPU**: is an RTX 4070 or 5070 machine available for a performance check before P2?
