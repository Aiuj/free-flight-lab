# P0 Task Board

Live status of [P0](p0-prove-the-inputs.md). Agents claim, update and hand over tasks here (AGENTS.md §8). Keep each line short. Details go in commits, reports and decision records.

**Status values:** `todo` · `in progress` · `review` · `done` · `blocked` · `pending evidence`
**By:** `A` agent · `A→O` agent prepares, owner performs or confirms · `O` owner

## Prerequisites

| ID | Item | By | Status | Notes |
|---|---|---|---|---|
| X0 | Visual Studio 2026 toolchain, long paths ([local-setup.md](../../setup/local-setup.md) §2.1, §3.1) | O | done | VS 18 Community + MSVC 14.50/14.52 + Windows SDK `10.0.22621.0` + `LongPathsEnabled=1` verified by C++ CI and UE 5.8.4 `Build.bat` / `RunUAT` |
| X1 | Local pilot meeting | A→O | todo | `docs/reports/p0/site-endpoints-template.md` ready |
| X2 | Authorized IGC flights and consent | O | todo | Needs X5 first |
| X3 | Headset session | O | in progress | Owner confirmed VR display in Quest 3 on 2026-12-19 (`docs/reports/p0/headset-compatibility.md`); HUD repositioned into VR FOV for recheck |
| X4 | Hosted CI decision | O | done | Owner decided 2026-12-19: CI stays local only (`scripts/ci.ps1`), no hosted runner; [ADR-0007](../../decisions/0007-local-ci-only.md) |
| X5 | Data folders and environment variables ([local-setup.md](../../setup/local-setup.md) §3.2) | O | done | `D:\windsim\{data,cache,private}` created and User env vars `WINDSIM_DATA`, `WINDSIM_CACHE`, `WINDSIM_PRIVATE` set |
| X6 | Licence approvals | A→O | done | Owner approved all X6 licences on 2026-12-19 in `docs/dependencies.md §6`; derived IGN terrain kept local-regenerated (not committed) |
| X7 | WindNinja 4.0.0 install ([local-setup.md](../../setup/local-setup.md) §2.6) | A→O | review | Codex + Claude, 2026-12-19. CLI reports 4.0.0; X6 approved; installer `WindNinja-4.0.0-win64.exe` SHA-256 + Forest Service signature recorded in `dependencies.md` (release zip matches GitHub digest) |

## Tasks

| ID | Task | By | Depends on | Status | Agent, date | Notes |
|---|---|---|---|---|---|---|
| A1 | Git repository and layout | A | — | review | repo-infra, 2026-12-19 | `git init -b main`, `.gitignore`, `.gitattributes` (LFS), `.clang-format`; verified by verifier |
| A2 | Dependency register | A→O | — | review | docs-specs, 2026-12-19 | `docs/dependencies.md` & `ADR-0005` (Eigen >12 mo check + X6 checklist); awaits owner X6 sign-off |
| A3 | Scripts and CMake presets | A | A1, X0 | review | repo-infra, 2026-12-19 | `scripts/*.ps1`, `CMakeLists.txt`, `CMakePresets.json` (`win-debug`/`win-release`/`win-release-core`); all 3 presets build & pass CTest |
| A4 | Local CI script | A | A3 | review | repo-infra, 2026-12-19 | `scripts/ci.ps1` + `cmake/CheckDependencyRule.cmake`; full CI exited 0 (`PASS: All CI checks passed`) |
| A5 | uv project | A | A1, A2 | review | python-demo, 2026-12-19 | `.python-version` (3.13), `pyproject.toml`, `uv.lock`; `ruff` & `pytest` (32/32) pass; Rasterio `1.5.2` (GDAL `3.12.2`) & PyVista `0.49.3` verified on EPSG:2154 GeoTIFF fixture |
| B1 | Conventions and math types | A | A3 | review | docs-specs + cpp-sim, 2026-12-19 | `docs/conventions.md` + `ADR-0003` frozen; `libwindsim/core` math/frames pass `windsim_test_core` |
| B2 | Fixed-tick clock | A | B1 | review | cpp-sim, 2026-12-19 | `FixedClock` (`uint64`, `t = tick * dt`, B2 rule) passes `windsim_test_core` |
| B3 | RNG streams | A | B1 | review | cpp-sim, 2026-12-19 | Counter-based `RngStream` passes `windsim_test_core` |
| B4 | Sport interface and registry | A | B1 | review | cpp-sim, 2026-12-19 | `SportDescriptor`, `Sport`, `WorldQuery`, `SportRegistry` compile cleanly without sports |
| B5 | Session and C API v0 | A | B4, C1 | review | cpp-sim, 2026-12-19 | `Session` + pure-C99 `windsim.h` pass `windsim_test_capi_c` |
| B6 | Recording, replay, state hash | A | B5 | review | cpp-sim + docs-specs, 2026-12-19 | JSONL v0 + 64-bit FNV-1a `StateHasher` + `ADR-0002` pass mismatch & replay tests |
| B7 | Headless host scheduler | A | B6 | review | cpp-sim, 2026-12-19 | 72/90 Hz/stalls bounded catch-up passes `windsim_test_core` |
| B8 | windsim-cli | A | B6 | review | cpp-sim, 2026-12-19 | `apps/windsim-cli` (`info`, `run`, `replay`, `verify`) builds across all presets |
| B9 | Drift point and architecture test | A | B6, C3 | review | cpp-sim + docs-specs, 2026-12-19 | `test.drift_point` + `scenarios/drift-point-uniform.json` pass `windsim_test_architecture` in `win-release-core` |
| B10 | pybind11 module (optional) | A | B5, A5 | todo | | Optional |
| C1 | Site manifest v0 | A | B1 | review | cpp-sim, 2026-12-19 | `SiteManifest` v0 loader/validator passes `windsim_test_world` |
| C2 | Terrain provider | A | C1 | review | cpp-sim, 2026-12-19 | `.r16` `HeightmapTerrain` (NW-SE diagonal, normals, `in_bounds`) passes `windsim_test_world` |
| C3 | Wind providers | A | C1, C2 | review | cpp-sim, 2026-12-19 | `UniformWind`, `GriddedWind` (.wsgrid trilinear), `SyntheticRidgeWind` pass `windsim_test_world` |
| C4 | Atmosphere | A | B1 | review | cpp-sim, 2026-12-19 | ISA `Atmosphere` passes `windsim_test_world` |
| D1 | Wing sheet and generic wing | A | B4 | review | docs-specs + cpp-sim, 2026-12-19 | `equipment/paragliding/generic-en-b-p0.json` (all unvalidated values labelled `estimate`) + C++ `WingSheet` v0 |
| D2 | Command and snapshot schemas | A | B6 | review | cpp-sim, 2026-12-19 | Quantized `ParaglidingCommand` (1/10,000) & `ParaglidingSnapshotPayload` v0 |
| D3 | 6-DOF dynamics and aerodynamics | A | B4, C3, C4, D1 | review | cpp-sim + python-demo, 2026-12-19 | Two-panel rigid 6-DOF model (C++ & Python prototype) + `scenarios/romaniere-*.json` |
| D4 | Integrators | A | D3 | review | cpp-sim + python-demo, 2026-12-19 | RK4 & semi-implicit Euler with quaternion normalization pass CTest & `pytest` |
| D5 | Airborne start and touchdown | A | D3, C2 | review | cpp-sim + python-demo, 2026-12-19 | Verified in CTest & Python demo (`touchdown_err = 0.0094 m`, replay hash `0xefc8930382c8772c`) |
| D6 | 6-DOF test suite | A | D4, D5, B7 | review | cpp-sim + python-demo, 2026-12-19 | `windsim_test_paragliding` & `pytest` (26/26) pass in `scripts/ci.ps1` |
| D7 | Integration rate study | A | D6 | review | cpp-sim, 2026-12-19 | `libwindsim/tests/bench_rate_study.cpp`, `ADR-0001`, `docs/reports/p0/integration-rate.md`; RK4 @ 1,000 Hz chosen, p99 `1.8 µs` (0.18% of budget on Ryzen 9 9950X) |
| E1 | Terrain acquisition | A | A5, X6 | review | python-demo, 2026-12-19 | `tools/site_pipeline/acquire_ign.py` + `romaniere_sources.json`; 9 real IGN RGE ALTI 1 m tiles (`137.3 MiB`, SHA-256 verified in `D:\windsim\data\ign_rge_alti\`) |
| E2 | Resampling to the site frame | A | E1, C1 | review | python-demo, 2026-12-19 | `tools/site_pipeline/resample_site.py`; real `sites/romaniere-barres-rouges/` (git-ignored) + `D:\windsim\cache\windninja\romaniere_20m.tif`; horiz error `0.000000 m`, vert RMSE `0.0043 m` |
| E3 | Endpoint check and pilot map pack | A→O | E2, X1 | in progress | python-demo, 2026-12-19 | Agent prep done: `docs/reports/p0/site-endpoints.md` (real IGN Launch 1875 = `251.16 m`, Landing 1876 = `109.76 m`) + `build/demo/pilot_map_pack.png`; pilot confirmation *pending* `X1` |
| E4 | IGC parser | A | A5 | review | python-demo, 2026-12-19 | `tools/igc/parser.py` & 9 synthetic fixtures covering all §6.3 cases pass `pytest` |
| E5 | Tracks in the site frame | A→O | E2, E4, X2 | in progress | python-demo, 2026-12-19 | `tools/igc/site_track.py` & `tools/analysis/demo.py` verified on synthetic track (`build/demo/`); real tracks await X2 |
| E6 | Viewer comparison | A→O | E5 | blocked | | Awaits E5 real tracks & owner comparison in Syride/XCTrack/XContest |
| F1 | First WindNinja run | A | A2, E2, X7 | review | python-demo, 2026-12-19 | 3 real WindNinja 4.0.0 momentum solves (`180°`/`202.5°`/`191.25°` @ 6 m/s, 50 m mesh, 8 threads) on `romaniere_20m.tif`, mean `43.17 s`/solve |
| F2 | Output inspection | A | F1 | review | python-demo, 2026-12-19 | PyVista/VTK inspection of `vtkStructuredGrid` (`104×104×20`, EPSG:32631, NGF-IGN69 MSL, `w ∈ [-0.972, +2.401] m/s`) + `build/demo/windninja_vtk_inspection.png` |
| F3 | Wind importer | A | F2, C3 | review | python-demo, 2026-12-19 | `tools/windninja/import_vtk.py` → `.wsgrid` v0 (`sites/romaniere-barres-rouges/wind/*.wsgrid`, RMSE `0.019 m/s` vs VTK) + offline synthetic VTK round-trip test |
| F4 | Three solves and transects | A | F3, E3 | review | python-demo, 2026-12-19 | `docs/reports/p0/ridge-wind.md` + `build/demo/windninja_f4_transects.png`: midpoint blend RMSE `0.0196 m/s`, sign agreement `100.00%`, windward lift `+1.05..+1.45 m/s`; pilot wind directions *pending* `X1` |
| F5 | Synthetic ridge field | A | C3 | review | python-demo + cpp-sim, 2026-12-19 | `southerly_6p5ms_synthetic.wsgrid` (`"generator": "synthetic"`, windward max `w@20m = +3.62 m/s`) verified in C++ & Python |
| G1 | Unreal project | A | X0, A1 | review | cpp-sim + repo-infra, 2026-12-19 | `scripts/unreal.ps1 build` passed (37.5 s, MSVC 14.50 + SDK `10.0.22621.0`, `DefaultBuildSettings=V7`) |
| G2 | Minimal level and package | A | G1 | review | cpp-sim, 2026-12-19 | `P0_SmokeTest.umap` generated; `AWindSimGameMode`/`AWindSimPlayerController`/`AWindSimHUD` (`Esc` quit, `R` VR recenter, `F` fullscreen, `WASD` + mouse, live FPS/OpenXR/`libwindsim` HUD); `WindSim.P0.SmokeTest` passed headless; Win64 Dev repackaged (`build\packages\Windows\WindSimUE.exe`) |
| G3 | Headset check | A→O | G2, X3 | in progress | Owner, 2026-12-19 | VR rendering in Quest 3 confirmed (`docs/reports/p0/headset-compatibility.md`); fixed VR HUD placement (centered at 56% Y) and repackaged; remaining controller/recenter/frame-time checks pending |
| G4 | C API stub in Unreal (optional) | A | G1, B5 | review | cpp-sim, 2026-12-19 | Packaged `WindSimUE.exe` logs `WindSimUE started with libwindsim C API v0.1.0` and loads `/Game/Maps/P0_SmokeTest` |
| H1 | Clean checkout test | A | All | todo | | After P0 tasks & owner merge |
| H2 | Exit report and P1 re-estimate | A→O | H1 | todo | | After H1 |

## Human steps waiting for the owner

1. **X1 / X2 (Pilot meeting & IGC tracks)**: Meet the local pilot to confirm the Barres Rouges launch patch (FFVL 251 m vs Syride 260 m) and wind directions using `docs/reports/p0/site-endpoints.md` and `build/demo/pilot_map_pack.png`, and store authorized IGC flights + written consent in `%WINDSIM_PRIVATE%`.
2. **X3 / G3 (Quest 3 Link session)**: Launch the packaged build `build\packages\Windows\WindSimUE.exe` in VR mode with Quest 3 over USB 3 Link, verify head tracking / controller poses / recentering / empty-scene frame times, and fill out `docs/reports/p0/headset-compatibility-template.md` (save as `headset-compatibility.md`).
3. **Review & merge**: Review the verified P0 deliverables (`E1–E3`, `F1–F4`, `G2` HUD/controls, and updated `p0-status.md`) and merge/commit as desired.

## Follow-ups noticed during tasks

- **Standalone `uv` install**: `uv` currently resolves to `%LOCALAPPDATA%\hermes\bin\uv.exe`; reinstall standalone via `winget install --id astral-sh.uv` per [local-setup.md](../../setup/local-setup.md) §2.3.
- **OpenXR loader version note (G3)**: The headless `-nullrhi` smoke run of `WindSimUE.exe` logged `XR_ERROR_RUNTIME_UNAVAILABLE` with an OpenXR 1.1 vs 1.0 loader note (expected without an active Link session); confirm clean runtime handshake with Meta Horizon Link during the owner G3 session.
- P1-C2/C3 review (Codex, 2026-12-20) reran P0 smoke automation. The Quest 3 controller, recenter and timing checks remain with the owner. See the [flight checklist](../../reports/p1/handling-feedback.md).
P3-flight recovery in review, Codex 2026-12-21. Unreal build slot released. Independent review findings addressed. CI, 20 Unreal tests and packaged desktop sky check passed. Quest handling and performance checks remain with the owner per [flight notes](../../setup/flight-handling.md).
P3-flight independent review (Codex reviewer, 2026-12-21) — Preserve custom weather across session recreation, clear cloud cues on wind mode changes, decouple brake release from launch and shift ramps, and check symmetric deep-brake drag. Static review only.
P3-quest-grab in review, Codex 2026-12-21, Unreal build slot released. Mode transitions asserted and rigging updated independently after review. CI, 20 Unreal tests and packaged desktop cloud check passed. Owner to verify held loops, release and cloud visibility after A in Quest 3 per [flight notes](../../setup/flight-handling.md).
P3-quest-grab independent review (Codex, 2026-12-21). The cloud test can pass if wind switching fails. Assert the mode actually changes. Hand motion over 5 mm invalidates the whole canopy mesh, so check Quest frame timing. Static review only.
P3-thermal-flow in progress, Codex 2026-12-21, Unreal slot claimed.
P3-thermal-flow independent review (Codex, 2026-12-21). Keep the 1.1 m/s parcel transport floor out of lift amplitude, preserve the ground-relative tracer layer on respawn, and distinguish strong lift from identified thermal cores in tests. Static review only.
P3-thermal-flow build verification, Codex 2026-12-21: Unreal slot released; editor build, 20 headless Unreal tests, Windows package and headless package startup passed. Full CI remains incomplete: Ninja asserted in win-debug on two attempts; pilot and Quest validation remain pending.
Build follow-up, Codex 2026-12-21: disabled unused C++20 module scanning after repeated Ninja dyndep assertions; full local CI and an incremental win-debug build passed, including header-dependency checks.
P3-flight-comfort-visuals in review, Claude 2026-12-22, Unreal slot released. Full CI, 22 Unreal tests, Windows package and a packaged desktop screenshot passed. Desktop CSV sample at the start scene, 1600x900 on an RTX 5080: GPU 1.07 ms median, frame 1.99 ms median and 10.70 ms p99. This says nothing about VR stereo or the RTX 4070/5070 target. Quest 3 [checklist](../../setup/flight-handling.md#quest-3-checklist-owner) remains with the owner.

P3-lidar-metahuman in review, Claude 2026-12-22, Unreal slot released. Full CI, 23 Unreal tests, Windows package and a packaged desktop screenshot passed. Desktop CSV sample at the start scene, 1600x900 on an RTX 5080: GPU 1.19 ms median (was 1.07), frame 2.04 ms median and 8.45 ms p99. This says nothing about VR stereo or the RTX 4070/5070 target. Quest 3 [checklist](../../setup/flight-handling.md#quest-3-checklist-owner) remains with the owner.

P3-B1 lift visualization in review, Codex 2026-12-23, Unreal slot released. UTF-8 console CI, editor build, 27 Unreal tests, RTX 5080 desktop screenshots and a 150-frame Windows package run with -WindSimFlow passed. Owner to compare calm and thermal presets on Quest 3 per docs/setup/flight-handling.md.
P3-B1 independent static review, 2026-12-23. Terrain-layer sampling and class selection fixed. Tests cover mixed lift, ribbon motion, pause and removal in uniform wind. No remaining blockers identified.
