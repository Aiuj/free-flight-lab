# P1 Task Board

**Closed with owner approval on 2026-12-20.** See the [exit report](../../reports/p1/exit-report.md) for measurements and outstanding evidence.

Record of [P1 — First Desktop Flight at La Romanière](p1-first-desktop-flight.md). Agents claim, update and hand over tasks here ([AGENTS.md §8](../../../AGENTS.md#8-development-process)). Keep each line short. Details go in commits, reports and decision records.

**Status values:** `todo` · `in progress` · `review` · `done` · `blocked` · `pending evidence`
**By:** `A` agent · `A→O` agent prepares, owner performs or confirms · `O` owner

## Prerequisites & Carry-Overs from P0

| ID | Item | By | Status | Notes |
|---|---|---|---|---|
| P0-X6 / §6.1 | IGN RGE ALTI 1 m + IGN BD ORTHO 20 cm + UE Landscape approval | O | done | Approved 2026-12-19 in [dependencies.md §6.1](../../dependencies.md#61-site-visuals-approval-owner-for-p1-terrain-rendering); derived terrain/ortho/Landscape assets stay local-regenerated (git-ignored) |
| P0-X1 | Local pilot meeting (launch patch confirmation & landmarks) | A→O | todo | Does not block P1 desktop engineering; provisional spawn at FFVL 1875 (`43.7021, 4.9854`) |
| P0-X2 | Authorized private IGC tracks & consent in `%WINDSIM_PRIVATE%` | O | todo | Does not block P1 automation; overlay tests use synthetic site-frame fixtures |

## Tasks

| ID | Task | By | Depends on | Status | Agent, date | Notes |
|---|---|---|---|---|---|---|
| **P1-0** | P1 plan, status board, interface contracts & ADR-0008 | A | P0 baseline | done | p1-planner, 2026-12-20 | `p1-first-desktop-flight.md`, `p1-status.md`, `README.md`, `ADR-0008`; verified PASS by `verifier` |
| **P1-A1** | IGN BD ORTHO 20 cm acquisition (`acquire_ortho.py`) | A | P0-E2 | done | terrain-veg, 2026-12-20 | `6987a5b`: 49 tiles (`7×7`, 5.6×5.6 km, `109.0 MiB`) in `D:\windsim\data\ign_bd_ortho\` with SHA-256 manifest; zero new deps; verified PASS |
| **P1-A2** | UE Landscape `4033×4033` heightmap, `ue_terrain_meta.json` & ortho export | A | P1-A1 | done | terrain-veg, 2026-12-20 | `6987a5b`: `ue_landscape_heightmap.png` (`ZScale=100.0`, vertex max err `0.375 cm`, interior RMSE `8.94 cm`), `ortho_overview.png` (`4096×4096`), 8×8 20 cm `ortho_tiles/`; verified PASS |
| **P1-A3** | Aerial-imagery vegetation & landcover classifier (`vegetation.py`) | A | P1-A1, P1-A2 | done | terrain-veg, 2026-12-20 | `6987a5b`: `23,367` Provence instances (`12,608` garrigue, `6,341` dense forest, `3,990` scattered trees, `428` outcrops); Launch 1875 min `35.07 m >= 30 m`, Landing 1876 min `61.81 m >= 60 m`; `pytest` 38/38 & `ruff` PASS; visual audit of `build/demo/romaniere_ortho_vegetation.png` PASS |
| **P1-B1** | C API v0.2 (`windsim.h`, `windsim_capi.cpp`) | A | P0-B5, P0-C3 | done | cpp-sim, 2026-12-20 | `982820a`: `windsim.h` v0.2.0 (site/GriddedWind load, `ws_session_set_wind` cached, `ws_session_query_terrain/wind`, `ws_session_telemetry`, POD codecs, JSONL replay, debug flags); added `win-dev` (`/MD`, `TEST_SPORTS=ON`), `win-release` keeps `TEST_SPORTS=OFF`; verified PASS |
| **P1-B2** | P1 La Romanière scenarios & CTest ridge-vs-uniform regression | A | P1-B1 | done | cpp-sim, 2026-12-20 | `982820a`: `scenarios/romaniere-p1-{ridge,uniform}.json`, `windsim.p1.capi` 25 s ridge pass `+34.788 m` gain vs uniform (`w=+1.256 m/s`), reset/debug/round-trip hash invariance; `win-release-core` 6/6, `win-release` 6/6, `win-debug` 7/7, `win-dev` 7/7 PASS |
| **P1-C1** | WindSimUE C++ Host Adapter & `test.drift_point` marker | A | P1-B1 | done | ue-host, 2026-12-20 | Talks to `libwindsim` strictly via `windsim.h` v0.2.0 (`Shipping` links `win-release`); 1000 Hz fixed-step + bounded catch-up + interpolation; `paragliding` & `test.drift_point` (`T`), `W` wind toggle, `R` restart, `O` overlay; verified PASS |
| **P1-C2** | Headless `P1_Romaniere.umap` Landscape, BD ORTHO & HISM vegetation | A | P1-A2, P1-A3 | done | ue-host, 2026-12-20 | `scripts/unreal.ps1 generate-p1`: `4033×4033` Landscape + `T_RomaniereOrtho` + `23,367` HISM instances (4 Provence meshes, VR distance culling, clear Launch/Landing + windsock/T), no Lumen / no RT; derived assets git-ignored; verified PASS |
| **P1-C3** | Desktop controls, canopy/lines visual, vario/wind audio, HUD & path overlay | A | P1-C1 | done | ue-host, 2026-12-20 | Keyboard + gamepad controls + free-look (`WindSimFlightPawn`), 20-section procedural canopy & lines (`WindSimCanopyComponent`), procedural vario + wind audio (`WindSimAudioComponent`), telemetry HUD + sparkline (`WindSimHUD`), decoupled 3D climb ribbon (`WindSimPathOverlayActor`); verified PASS |
| **P1-C4** | Headless UE automation tests (`WindSim.P1.*`) & Win64 package | A | P1-B2, P1-C2, P1-C3 | done | ue-host, 2026-12-20 | `scripts/unreal.ps1 build` PASS; `test` 5/5 PASS (`P0.SmokeTest`, `P1.DriftPointHostAdapter`, `OverlayReplayHashInvariance`, `RidgeVsUniformHeightGain` `+21.23 m`, `TerrainAndVegetationLoad` `23,367` instances / 0 clear-zone violations); `package` PASS (`build/packages/Windows/WindSimUE.exe`, 173 MiB pak) |
| **P1-D1** | Independent verification & full local CI (`scripts/ci.ps1`) | A | P1-A3, P1-B2, P1-C4 | done | verifier, 2026-12-20 | Independent audit of all P1 deliverables PASS (0 defects): `#include` & dependency rule, `/fp:precise`, git-ignore hygiene, `scripts/unreal.ps1 test` 5/5 PASS, full `scripts/ci.ps1` PASS |
| **P1-D2** | Desktop pilot flight & handling evaluation | A→O | P1-D1 | done | Codex and owner, 2026-12-20 | [Owner feedback](../../reports/p1/handling-feedback.md) accepted with detailed pilot manoeuvres carried to P2 |
| **P1-D3** | P1 exit report & P2 re-estimate | A→O | P1-D2 | done | Codex and owner, 2026-12-20 | [Exit report and P2 estimate](../../reports/p1/exit-report.md) |

## Closure review

The owner accepted the current VR experience and approved P1. The original task notes above describe the initial deliveries. The visual follow-ups below supersede their asset counts and presentation details.

A separate reviewer checked the three visual commits and found no blocking visual regression. The review identified the difference between vertex and interior height error, a possible initial airspeed transient and the need for per-tick hash checks. The reviewer also checked the new C API regression and found no blocking defect. The exit report covers the remaining limits. P0 pilot evidence and private track consent remain separate.

## Follow-Ups Noticed During P1

- **RTX 5080 vs target GPU**: Desktop timings measured on this workstation (RTX 5080) prove compatibility only, not RTX 4070/5070 target compliance (AGENTS.md §6); label GPU in `docs/reports/p1/exit-report.md`.
- **Reproducible site regeneration**: If regenerating git-ignored local site assets on a clean checkout, run `uv run python -m tools.site_pipeline.build_p1_site --verify-only` followed by `scripts/unreal.ps1 generate-p1`.

## P1-C2/C3 visual follow-up (done, Codex, 2026-12-20)

This supersedes the earlier C2/C4 counts. Rebuild the vegetation CSV before generating the map. The 16K IGN mosaic uses the existing 64 tiles. The site has 100,000 visual instances with zero clear-zone rejects. Each crown pole now has a single vertex and the mesh generator uses the editor build path. The VR instrument panel follows the eyes using a stereo layer. Left stick click or H toggles it. Desktop telemetry remains on the canvas.

Six Unreal tests passed, including P0 smoke, generated mesh bounds, mosaic dimensions, headset-relative panel placement, telemetry input and replay invariance. [Desktop and Quest 3 checks](../../reports/p1/handling-feedback.md) are tracked in the exit report.

The generator now backs up the old map under `build/p1-generation` and checks the final save message. The editor can exit successfully after a Python exception. The verified Win64 Development package on RTX 5080 loaded the 16384-square imagery and all 64 height textures at 512-square resolution on the first frame. Flight startup requests the height textures together and waits for them before flight, then returns to normal streaming. This may increase loading time. The offscreen capture is a visual check only. Ignore the benchmark-mode FPS display.

P1-C3 (done, Codex, 2026-12-20) moved the VR HUD into a single instrument row spanning 16.7 to 24.6 degrees below the forward sightline. CI, six Unreal tests and Win64 packaging passed. The owner accepted the current VR presentation. Click the left stick to toggle.

P1-C2 (done, Codex, 2026-12-20) hides the procedural pine and oak meshes in flight. The map retains their placements for future replacement. Shrubs, rocks, aerial imagery and landmarks remain visible. Verified with six Unreal tests, local CI and a packaged RTX 5080 desktop capture. Owner accepted the current VR presentation.
