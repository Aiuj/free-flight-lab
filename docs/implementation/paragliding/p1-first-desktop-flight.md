# P1 — First Desktop Flight at La Romanière: Implementation Plan

> Detailed plan for stage P1 of the [general design](../../design/general-design.md#p1--first-desktop-flight-at-la-romanière-68-weeks) (v0.8). P1 turns the proven P0 inputs (IGN RGE ALTI 1 m terrain, WindNinja 4.0.0 ridge wind, deterministic 6-DOF `libwindsim`, and UE 5.8.4 `WindSimUE`) into a flyable desktop ridge-soaring build at La Romanière–Barres Rouges with real aerial imagery, aerial-derived Provence vegetation, vario/wind audio, HUD telemetry, recorded path overlay, and headless verification.

| | |
|---|---|
| Version | 1.0 — 2026-12-20 |
| Status | Closed with owner approval, 2026-12-20 · [Exit report](../../reports/p1/exit-report.md) |
| Design reference | general-design.md v0.8: §3.1, §3.2, §4.1–4.4, §5.1–5.4, §6.2, §7.2–7.3, §8, §9 (P1) |
| Dependencies & visuals approval | [docs/dependencies.md](../../dependencies.md) (§4, §5, §6, §6.1 — owner approved 2026-12-19) |
| Conventions | [docs/conventions.md](../../conventions.md) (frozen ENU/FRD/ESU frames, wind, ticks, quantization) |
| Execution | AI coding agents under one human owner ([AGENTS.md](../../../AGENTS.md)) |
| Task board | [p1-status.md](p1-status.md) |

---

## 1. Grounding in P0 and Scope

### 1.1 What P0 already built (verified baseline)

- **Simulation core (`libwindsim`)**: C++20, `/fp:precise`, RK4 at 1,000 Hz ([ADR-0001](../../decisions/0001-simulation-rate-and-integrator.md), p99 step `1.8 µs` on Ryzen 9 9950X), canonical 64-bit FNV-1a replay hashing ([ADR-0002](../../decisions/0002-recording-format-and-state-hash.md)), `SiteManifest` v0, `.r16` `HeightmapTerrain` (NW–SE diagonal), `UniformWind`, `GriddedWind` (`.wsgrid` trilinear), `SyntheticRidgeWind`, `test.drift_point` (`win-release-core` builds cleanly without paragliding), rigid 6-DOF `paragliding` module with `generic-en-b-p0.json` (parameters labelled *estimate*), and pure-C99 `windsim.h` v0.1.0.
- **Real La Romanière terrain & wind (`sites/romaniere-barres-rouges/`, git-ignored)**:
  - 9 IGN RGE ALTI 1 m tiles in `%WINDSIM_DATA%\ign_rge_alti\` resampled into 4×4 `.r16` tiles (`1301×1301` each, `5201×5201` total over `[-2600, +2600]` m ENU, `height_scale_m = 0.01`, elevation `57.6–493.1 m` NGF-IGN69).
  - Launch FFVL 1875 at `(0.0, 0.0, 251.16 m)`; Landing FFVL 1876 at `(104.80, -699.97, 109.76 m)`.
  - 3 real WindNinja 4.0.0 momentum solves (`180°`, `191.25°`, `202.5°` at `6 m/s`, 50 m mesh) imported to `sites/romaniere-barres-rouges/wind/*.wsgrid` (`romaniere-wn4-180deg-6ms.wsgrid` has windward lift `+1.05..+1.45 m/s`).
- **Unreal Engine 5.8.4 host (`unreal/WindSimUE/`)**: Builds cleanly with MSVC 14.50 + SDK `10.0.22621.0`, links `libwindsim` static libraries via `windsim.h` only, passes headless `WindSim.P0.SmokeTest`, and packages Win64 Development (`build\packages\Windows\WindSimUE.exe`).

### 1.2 P0 carry-overs (still tracked, do not block P1 desktop engineering)

- **X1 / X2 (local pilot meeting & private IGC tracks)**: Provisional airborne spawn uses FFVL 1875 (`43.7021, 4.9854`); recorded path overlay tests use synthetic site-frame fixtures until authorized tracks are placed in `%WINDSIM_PRIVATE%`.
- **X3 / G3 (Quest 3 headset sign-off)**: VR playability belongs to P2; P1 keeps rendering VR-ready (no Lumen, no ray tracing, bounded HISM foliage budget) while delivering desktop flight first.

### 1.3 Out of scope for P1

- Ground handling, inflation, and foot launch (P2). P1 starts airborne near the Barres Rouges ridge and ends at touchdown or restart.
- PCVR flight controls and headset comfort sign-off (P2).
- Multi-direction wind library interpolation, procedural thermals, volumetric clouds, and turbulence (P3).
- Unapproved external land-cover datasets (ESA WorldCover, Corine, OSM, IGN LiDAR HD, IGN BD ORTHO IRC) — deferred per [dependencies.md §6.1](../../dependencies.md#61-site-visuals-approval-owner-for-p1-terrain-rendering) and documented as future options in [ADR-0008](../../decisions/0008-p1-terrain-ortho-vegetation-pipeline.md).
- Rewriting the 6-DOF model into 8–9 DOF or multi-section lifting-line upfront: per §9 P1, canopy sections, apparent mass, or pilot–wing coupling are added only in measured increments where pilot handling tests reveal a gap, with convergence and timing rerun after each change.

### 1.4 Exit criteria (from general-design.md §9 P1)

P1 is complete when every item below is recorded in `docs/reports/p1/exit-report.md` as *pass*, *fail*, or *pending evidence*:

1. **Architecture boundary (§3.2)**: The `test.drift_point` marker runs inside `WindSimUE` through the exact same `windsim.h` host adapter, and `win-release-core` continues to build and pass without the paragliding module.
2. **Terrain, ortho & vegetation parity**: `P1_Romaniere.umap` renders La Romanière as an Unreal Landscape textured with real IGN BD ORTHO 20 cm aerial imagery, with verified sub-centimetre vertical parity against `libwindsim` `HeightmapTerrain`, and aerial-imagery-derived Provence vegetation (HISM) that excludes the Barres Rouges limestone cliffs and keeps Launch 1875 and Landing 1876 clear.
3. **Desktop flight loop**: A pilot can fly the generic EN-B wing from an airborne start near Barres Rouges using keyboard or gamepad (left/right brake, weight shift, speed bar, free-look), hear vario and wind audio, view the live telemetry HUD, toggle the recorded path overlay (`O`), toggle Ridge vs Uniform wind (`W`), land, and restart (`R`) without developer intervention.
4. **Ridge lift verification**: On the same scripted pass at La Romanière, the WindNinja ridge wind case (`romaniere-wn4-180deg-6ms.wsgrid`) produces a repeatable height gain relative to the matching uniform wind (`180° @ 6 m/s`), verified in both CTest and headless UE automation (`WindSim.P1.*`).
5. **Determinism & overlay invariance**: Toggling the recorded path overlay or debug HUD leaves `ws_session_state_hash` identical at every tick; `ws_session_reset` restores exact initial state and replay hashes.
6. **Handling & performance evidence**: Local pilot handling feedback (glide to landing vs ridge passes, brake release, turn entry/recovery) is recorded (`A→O`, or *pending evidence* if pilot session awaits scheduling), and frame timings are logged labelled with the RTX 5080 hardware caveat (not proving RTX 4070/5070 target compliance).

---

## 2. Workstreams and Tasks

### Workstream A — High-Resolution Terrain, BD ORTHO & Aerial-Imagery Vegetation (`tools/site_pipeline/`)

| ID | Task | By | Size | Depends on | Done when |
|---|---|---|---|---|---|
| **P1-A1** | **IGN BD ORTHO 20 cm acquisition** (`tools/site_pipeline/acquire_ortho.py`) | A | S | P0-E2 | Tiled WMS-R requests (`ORTHOIMAGERY.ORTHOPHOTOS`, EPSG:2154) cover La Romanière `5.2 × 5.2 km` (+ margin) into `%WINDSIM_DATA%\ign_bd_ortho\` with SHA-256 checksums and provenance manifest (`romaniere_ortho_sources.json`). Offline pytest passes on synthetic tiles. |
| **P1-A2** | **UE Landscape heightmap & ortho export** (`tools/site_pipeline/export_ue_terrain.py` / `resample_site.py`) | A | M | P1-A1 | Generates `ue_landscape_heightmap.png` (`4033×4033` 16-bit PNG, exact `ZScale=100.0`), `ue_terrain_meta.json`, `ortho_overview.png` (`4096×4096` or `8192×8192`), and `ortho_tiles/` aligned 1:1 to `[-2600, +2600]` m. Quantitative pytest verifies height parity vs `HeightmapTerrain` (`< 0.05 m` max / `< 0.01 m` RMSE on smooth terrain, exact `0.0078125 m` Z step). |
| **P1-A3** | **Aerial-imagery vegetation & landcover classifier** (`tools/site_pipeline/vegetation.py`) | A | M | P1-A1, P1-A2 | Uses only approved packages (`numpy`, `rasterio`, `pyproj`, `matplotlib`) and approved data (BD ORTHO RGB + RGE ALTI slope/elevation) to compute RGB indices (`ExG`, `VARI`, `GLI`, brightness/shadow) + cliff slope masks + Launch 1875 / Landing 1876 clear zones. Outputs `landcover_classes.png`, `vegetation_instances.csv` (15k–45k deterministic seeded instances), `landcover_meta.json`, and diagnostic plot `build/demo/romaniere_ortho_vegetation.png`. Offline pytest + `ruff` pass. |

### Workstream B — C++ Simulation & C API v0.2 (`libwindsim/`, `scenarios/`)

| ID | Task | By | Size | Depends on | Done when |
|---|---|---|---|---|---|
| **P1-B1** | **C API v0.2 (`windsim.h` & `windsim_capi.cpp`)** | A | M | P0-B5, P0-C3 | Backwards-compatible `0.2.0`: `ws_session_create` loads real `SiteManifest`/`HeightmapTerrain`, `GriddedWind` (`.wsgrid`), `SyntheticRidgeWind`, `UniformWind`, `equipment.file`, and `initial_state`; adds `ws_session_set_wind`, `ws_session_query_terrain`, `ws_session_query_wind`, and pure-C POD pack/unpack helpers (`ws_paragliding_command_pack`, `ws_paragliding_snapshot_unpack`, `ws_drift_point_command_pack`). `win-release-core` builds and passes with zero paragliding deps. |
| **P1-B2** | **P1 La Romanière scenarios & CTest regression suite** | A | S | P1-B1 | `scenarios/romaniere-p1-ridge.json` and `scenarios/romaniere-p1-uniform.json` committed. CTest proves: (1) repeatable height gain in ridge wind vs uniform wind on identical scripted pass; (2) `ws_session_reset` restores exact replay hash; (3) `test.drift_point` runs cleanly through `windsim.h` in `win-release-core`. `scripts/ci.ps1` passes. |

### Workstream C — Unreal Engine `P1_Romaniere` Desktop Flight Host (`unreal/WindSimUE/`)

| ID | Task | By | Size | Depends on | Done when |
|---|---|---|---|---|---|
| **P1-C1** | **WindSimUE C++ Host Adapter & `test.drift_point` marker** | A | M | P1-B1 | Talks to `libwindsim` ONLY via `windsim.h`. Fixed-step accumulator with bounded catch-up and snapshot interpolation; supports both `paragliding` and `test.drift_point` marker mode; runtime Ridge↔Uniform wind toggle (`W`), instant restart (`R`), recorded path overlay toggle (`O`), and HUD toggle (`H`). |
| **P1-C2** | **Headless `P1_Romaniere.umap` terrain, ortho & HISM vegetation builder** | A | M | P1-A2, P1-A3 | Reproducible UE Editor Python / C++ pipeline builds `P1_Romaniere.umap` (Landscape from `ue_landscape_heightmap.png` + `ue_terrain_meta.json`, BD ORTHO material, `UHierarchicalInstancedStaticMeshComponent` Provence pines/garrigue/limestone rocks with LOD & distance culling, clear Launch 1875 & Landing 1876 with windsock/markers, Sky Atmosphere + Directional Light, **no Lumen / no ray tracing**). Derived terrain/ortho/Landscape assets stay git-ignored per `dependencies.md §6.1`. |
| **P1-C3** | **Desktop flight experience: controls, canopy/lines visual, audio, HUD, path overlay** | A | M | P1-C1 | Keyboard + gamepad controls (L/R brake, weight shift, speed bar, free-look); canopy + suspension lines mesh reacting to attitude & brake deflection; procedural vario beep + airspeed wind rush audio; HUD (airspeed, vario, ambient `w`, sink rate, MSL/AGL, wind mode, control bars/trace, replay hash, FPS); 3D recorded path overlay actor decoupled from simulation. |
| **P1-C4** | **Headless UE automation tests & Win64 package** | A | S | P1-B2, P1-C2, P1-C3 | `WindSim.P1.*` tests pass headless (`scripts/unreal.ps1 test`): `test.drift_point` marker motion, `P1_Romaniere` load & scripted pass, overlay replay-hash invariance, and ridge-vs-uniform height gain. `scripts/unreal.ps1 package` succeeds cleanly. |

### Workstream D — Verification, Handling Evaluation & Stage Exit

| ID | Task | By | Size | Depends on | Done when |
|---|---|---|---|---|---|
| **P1-D1** | **Independent verification & full local CI** | A | S | P1-A3, P1-B2, P1-C4 | Verifier agent confirms all P1 contracts, dependency rule, determinism, git-ignored data rules, `scripts/ci.ps1`, and `scripts/unreal.ps1 test`. |
| **P1-D2** | **Desktop pilot flight & handling evaluation** | A→O | S | P1-D1 | Owner/local pilot flies packaged `WindSimUE.exe` (`P1_Romaniere`): glide to landing vs ridge passes, brake release, turn entry & recovery, wind toggle, overlay toggle, restart. Findings recorded in `docs/reports/p1/handling-feedback.md`. Any 8–9 DOF / multi-section physics increments are scoped from measured gaps. |
| **P1-D3** | **P1 exit report & P2 re-estimate** | A→O | S | P1-D2 | `docs/reports/p1/exit-report.md` records pass/fail/pending for every §1.4 criterion, RTX 5080 frame timings (with GPU label), agent sessions, elapsed time, and revised P2 plan. |

---

## 3. Frozen Interface Contracts

### 3.1 Terrain & Ortho Contract (`sites/romaniere-barres-rouges/terrain/`, git-ignored)

All derived terrain and ortho files are regenerated locally by `tools/site_pipeline/` and never committed (`docs/dependencies.md §6.1`).

- **`ue_landscape_heightmap.png`**:
  - 16-bit unsigned grayscale PNG, **`4033 × 4033`** pixels (valid UE5 Landscape grid: `32 × 32` components, `2 × 2` sections/component, `63` quads/section).
  - Orientation: north-to-south (`row 0` = `y_max = +2600.0 m`, `col 0` = `x_min = -2600.0 m`), mapping directly to UE ESU (`X_UE = +100·x`, `Y_UE = -100·y`, `Z_UE = +100·z`, [conventions.md §5](../../conventions.md#5-unreal-engine-boundary-p1)).
  - Resampled bilinearly from the exact `.r16` heightmap tiles used by `libwindsim::HeightmapTerrain`.
  - Exact Z encoding using UE native `ZScale = 100.0` (`z_zero_m = 0.0`, `z_max_m = 512.0`, covering La Romanière's `57.6–493.1 m` range with `0.78125 cm` step):
    $$h_{\text{u16}} = \operatorname{round}\!\bigl(\operatorname{clamp}(z_m,\ 0,\ 511.9921875) \times 128.0\bigr)$$
    $$z_{\text{UE,cm}} = 25600.0 + (h_{\text{u16}} - 32768) \times \frac{100.0}{128.0}$$
  - UE Landscape actor transform:
    - `location_cm`: `[-260000.0, -260000.0, 25600.0]`
    - `scale_cm`: `[128.96825396825398, 128.96825396825398, 100.0]`
- **`ue_terrain_meta.json`** (schema v0): records `heightmap_file`, `heightmap_sha256`, `width_px`, `height_px`, `landscape_components`, `sections_per_component`, `quads_per_section`, `bounds_enu_m`, `elevation_m`, `ue_transform`, and `ortho` (`overview_file`, `detail_tiles_dir`, `tile_grid`, `tile_resolution_m`, `uv_mapping`, `attribution`, `licence`).
- **Ortho textures**:
  - `ortho_overview.png`: `4096 × 4096` or `8192 × 8192` RGB PNG covering `[-2600, +2600]` m north-to-south (`u = (x - x_min)/(x_max - x_min)`, `v = (y_max - y)/(y_max - y_min)`).
  - `ortho_tiles/ortho_<tx>_<ty>.png`: high-resolution 20 cm tiles aligned to the `4 × 4` site tile grid.
  - Raw WMS-R downloads live in `%WINDSIM_DATA%\ign_bd_ortho\` with SHA-256 checksums.

### 3.2 Aerial-Imagery Vegetation & Landcover Contract (`sites/romaniere-barres-rouges/landcover/`, git-ignored)

Derived strictly from approved **IGN BD ORTHO 20 cm** RGB + **IGN RGE ALTI 1 m** terrain using only approved packages (`numpy`, `rasterio`, `pyproj`, `matplotlib`). See [ADR-0008](../../decisions/0008-p1-terrain-ortho-vegetation-pipeline.md) for classification rationale and deferred future data sources.

- **`landcover_classes.png`**: 8-bit single-channel PNG covering `[-2600, +2600]` m north-to-south. Class IDs:

| Class ID | Name | Typical Provence feature | UE HISM representation |
|---|---|---|---|
| `0` | `open_grass_meadow` | Grass, fields, launch/landing patches | Ground ortho texture only |
| `1` | `bare_rock_cliff` | Barres Rouges limestone cliffs (`slope > ~38°` or bright bare rock) | Ground ortho texture only (no trees!) |
| `2` | `road_built_up` | Roads, tracks, roofs, paved areas | Ground ortho texture only |
| `3` | `garrigue_scrub` | Low Mediterranean garrigue / maquis shrubs (`0.5–2.5 m`) | HISM shrub mesh |
| `4` | `scattered_trees` | Isolated Aleppo pines / holm oaks (`3–10 m`) | HISM pine/oak mesh |
| `5` | `dense_forest` | Closed-canopy pine/oak woodland (`6–14 m`) | HISM dense pine/oak mesh |
| `6` | `rock_outcrop` | Scree / limestone boulders near ridges & slopes (optional) | HISM rock mesh |

- **`vegetation_instances.csv`**: UTF-8, LF, invariant culture (`.` decimals), header:
  ```csv
  east_m,north_m,up_m,class_id,height_m,crown_radius_m,yaw_deg
  ```
  - `up_m` is sampled directly from `HeightmapTerrain` at `(east_m, north_m)` so bases sit flush on the terrain.
  - **Clear-zone invariant**: zero instances with `class_id ∈ {3, 4, 5, 6}` within `30 m` of Launch 1875 `(0.0, 0.0)` or within `60 m` of Landing 1876 `(104.80, -699.97)`.
  - **VR-ready budget**: `15,000–45,000` deterministic seeded instances across `5.2 × 5.2 km` (denser in the ridge/valley flight corridor, sparser at outer margins).
- **`landcover_meta.json`**: provenance, class table, clear-zone definitions, RNG seed, per-class counts, and SHA-256 of `landcover_classes.png` and `vegetation_instances.csv`.

### 3.3 C API v0.2 Contract (`libwindsim/capi/include/windsim/capi/windsim.h`)

Backwards-compatible minor bump (`WINDSIM_API_VERSION_MAJOR = 0U`, `MINOR = 2U`, `PATCH = 0U`). Pure C99; `core` and `world` never include sport or Unreal headers; Unreal sees only `windsim.h`.

1. **Extended `ws_session_create` & `ws_session_create_from_file` JSON loading**:
   - Loads real `SiteManifest` + `HeightmapTerrain` when `"site": { "manifest": "<path>" }` is present (retains flat-terrain fallback for unit tests).
   - Loads `GriddedWind` (`"wind": { "type": "gridded", "wsgrid": "<path>" }`), `SyntheticRidgeWind`, or `UniformWind` (`from_deg`/`speed_ms` or `velocity_enu`).
   - Reads `"equipment": { "file": "<path>", "pilot_harness_mass_kg": ... }`, `"simulation": { "tick_rate_hz", "integrator", "seed" }`, and `"initial_state": { "position_m", "heading_deg", "pitch_deg", "roll_deg", "airspeed_ms" }`.
2. **Runtime wind switch without reloading terrain**:
   ```c
   ws_status_t ws_session_set_wind(ws_session_t* session, const char* wind_json);
   ws_status_t ws_session_wind_description(const ws_session_t* session, char* out_buf, size_t cap);
   ```
   Replaces the world's active wind provider immediately (caching loaded `.wsgrid` files by path for zero-I/O toggling); persists across `ws_session_reset` so Ridge vs Uniform comparison passes are instantaneous.
3. **Read-only world queries, telemetry & debug/replay helpers (never mutate simulation state or RNG)**:
   ```c
   typedef struct ws_terrain_sample {
       double height_m;
       ws_vec3_t normal;
       uint8_t in_bounds;
   } ws_terrain_sample_t;

   ws_status_t ws_session_query_terrain(const ws_session_t* session, double east_m, double north_m,
                                        ws_terrain_sample_t* out_sample);
   ws_status_t ws_session_query_wind(const ws_session_t* session, ws_vec3_t position_enu,
                                     ws_vec3_t* out_wind_enu);
   ws_status_t ws_session_telemetry(const ws_session_t* session, ws_telemetry_t* out_telemetry);
   ```
   - `ws_telemetry_t` aggregates position, attitude, velocity, angular velocity, airspeed, groundspeed, vertical speed (vario), sink rate, ambient wind (including `w`), altitude MSL/terrain/AGL, alpha/beta, applied controls, flight state, tick, tick rate, state hash, sport ID, and wind description.
   - `ws_session_export_recording_jsonl`, `ws_session_replay_jsonl`, and `ws_session_set_debug_flags` / `ws_session_get_debug_flags` support recording/replay and automated debug-flag invariance tests.
4. **Pure-C POD command/snapshot codecs (no link dependency on sport libraries; available in `win-release-core`)**:
   - `ws_paragliding_command_pack(double brake_left, double brake_right, double weight_shift, double speed_bar, uint8_t out_buf[16])` → exact 1/10,000 quantized v0 payload.
   - `ws_paragliding_snapshot_unpack(const uint8_t* payload_buf, size_t payload_size, ws_paragliding_snapshot_t* out_pg)` → decodes `airspeed_ms`, `alpha_rad`, `beta_rad`, `vertical_speed_ms`, `smoothed_brake_left`, `smoothed_brake_right`, `smoothed_weight_shift`, `smoothed_speed_bar`, `local_wind_enu`, `touchdown`.
   - `ws_drift_point_command_pack(double gain, double nudge_east, double nudge_north, uint8_t out_buf[24])` → drives `test.drift_point` cleanly from Unreal.
   - **CRT / test-sport linking rule**: Unreal Development/Editor links `/MD` Release CRT; `win-dev` (`Release` CRT, `WINDSIM_WITH_PARAGLIDING=ON`, `WINDSIM_WITH_TEST_SPORTS=ON`) enables `test.drift_point` verification inside `WindSimUEEditor`, while Shipping builds strictly link `win-release` (`WINDSIM_WITH_TEST_SPORTS=OFF`, per AGENTS.md §3).
5. **P1 Scenarios**:
   - `scenarios/romaniere-p1-ridge.json`: real `sites/romaniere-barres-rouges/manifest.json` + `romaniere-wn4-180deg-6ms.wsgrid` + airborne start near Barres Rouges ridge (`generic-en-b-p0.json`).
   - `scenarios/romaniere-p1-uniform.json`: identical site, wing, and airborne start with uniform `180° @ 6.0 m/s` wind.

---

## 4. Rendering, Controls, and Verification Rules

- **VR-ready rendering discipline (AGENTS.md §6, design §3.1)**: No Lumen and no ray tracing in `P1_Romaniere.umap`. Use Sky Atmosphere + Directional Light + HISM distance culling/LODs. All frame timings must state the hardware (**RTX 5080**, faster than the RTX 4070/5070 target).
- **Determinism (AGENTS.md §10)**: Physics runs fixed ticks (`t = tick * dt`, `/fp:precise`). Unreal interpolates snapshots for rendering, never feeds visual state back to `libwindsim`, and verifies that toggling the recorded path overlay (`O`) or HUD (`H`) leaves `ws_session_state_hash` bit-identical.
- **Privacy (AGENTS.md §7)**: Automated tests use synthetic site-frame tracks only. Private pilot IGC files remain strictly in `%WINDSIM_PRIVATE%`.
- **Attribution**: Credits / HUD / README display `IGN — RGE ALTI 1 m` and `IGN — BD ORTHO® 20 cm` under Licence Ouverte v2.0 (Etalab).
