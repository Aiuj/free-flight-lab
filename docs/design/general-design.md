# Free Flight Lab — General Design Document

> A PC and PCVR wind sports simulator built around real sites and weather. Paragliding ships first, followed by kitesurfing on the same simulation core.

| | |
|---|---|
| Version | 0.10 — 2026-12-27 (phase coverage in §9) |
| Status | Design under implementation. P4 in progress, see [§9 Progress](#progress). This document states the target, not what the game does today |
| Scope | Architecture, technology choices, development phases |
| Related | [open-source-survey.md](open-source-survey.md) — existing projects to reuse |

---

## 1. Vision and goals

### 1.1 What the player should feel
- **Paragliding**: first reproduce a familiar flight at La Romanière–Barres Rouges. Make Planfait / Annecy the main playable site. Feel the wing rise overhead, fly with brakes and weight shift, find lift, return to the landing field and compare the flight with a real track.
- **Kitesurfing**: launch from a real shoreline, feel the pull change as the kite crosses the wind window, waterstart, ride upwind and return to shore.

**Release order.** Phase 1 delivers paragliding independently. Phase 2 starts after the paragliding release and adds kitesurfing as a separate sport module.

### 1.2 Measurable goals
| Goal | Criterion |
|---|---|
| Flight realism | Target ≤ 5% error per independently measured polar metric at matched loading and air density. Report missing evidence separately (§4.4). |
| VR performance | Stable 90 Hz on Quest 3 in PCVR with an RTX 4070 / 5070; 72 Hz minimum in "comfort" mode |
| Physics | Fixed step chosen by convergence and timing tests. Repeatable on the same build and platform across render rates. |
| Sites | Target < 1 h elapsed for a playable base site including its standard wind cases, plus < 1 h manual work. Report optional CFD separately. |
| Equipment | Versioned wing sheet, automatic fitting and a separate report of independent evidence |
| Weather | "Today's weather" mode from real models (AROME, ICON-D2, GFS) + reproducible "scenario" mode |

### 1.3 Out of initial scope
Paramotor, speed riding, wingfoil, multiplayer (planned late), standalone Quest build (studied in P9).

---

## 2. Feasibility summary

The first feasibility test is a repeatable flight at one ridge. The estimates below are hypotheses until the team measures that flight on target hardware.

| Area | Feasibility | Notes |
|---|---|---|
| Paraglider flight | Medium | Begin with rigid-body dynamics and measured polars. Independent handling data and incident validation are the main uncertainties. |
| Real terrain | High | Open DEMs (IGN RGE ALTI, Copernicus DEM, swissALTI3D), orthophotos, Cesium. |
| Wind over terrain | Medium | Test solve time, storage and vertical velocity on one ridge before scaling. |
| Thermals | Medium | Procedural models driven by insolation, slope aspect, land cover: believable, not predictive. |
| Real weather | High | Open APIs (Open-Meteo, Météo-France), downscaled over terrain. |
| Commercial wings | Medium | Manufacturer data is incomplete (polars rarely published) → calibration from archetypes + independent tests. |
| VR controls | Medium | Hand tracking works but has no force feedback; controllers or physical peripherals recommended for real realism. |

---

## 3. Technology choices

### 3.1 Engine: Unreal Engine 5 (recommended)

| Criterion | Unreal Engine 5.x | Unity 6 |
|---|---|---|
| Huge open worlds | World Partition, native streaming, HLOD | Possible, more custom tooling |
| Real-world terrain | **Cesium for Unreal** (mature, open source), 3D Tiles, georeferencing | Cesium for Unity (less mature) |
| Procedural vegetation | Native PCG Framework | Third-party tools |
| Sky / clouds | Sky Atmosphere + Volumetric Clouds built in (key for cumulus) | HDRP, less complete, and HDRP is discouraged for VR |
| VR | Native OpenXR, Meta XR plugin | Native OpenXR, very good on standalone Quest |
| Physics code | Native C++, full engine access | C# (+ Burst/Jobs), also very good |
| Standalone Quest | Heavy | Better choice |

**Decision: Unreal Engine 5 in PCVR** (Quest 3 / 3S via Link, Air Link or Steam Link, OpenXR). The deciding factors are native C++ integration, volumetric clouds and large-world streaming. Unity would only become relevant if standalone Quest were the primary target.

VR rendering constraints to respect from day one:
- **No Lumen and no ray tracing in VR**: lighting via Sky Atmosphere + dynamic directional light + Distance Field AO / virtual shadow maps within budget.
- Test **forward vs deferred** early (forward = crisp MSAA, fewer features; deferred = Nanite, richer volumetric clouds). Measure, don't assume.
- Instanced stereo, upscaling (DLSS/FSR/TSR), foveated rendering where available through OpenXR.
- Frame budget at 90 Hz: 11.1 ms per displayed frame. Target ~8 ms GPU and < 4 ms game thread including snapshot transfer. Profile the simulation worker separately (§4.3).

### 3.2 Software architecture — shared world, separate sport modules

The same C++20 simulation runs in the headless test bench, Python analysis tools and Unreal. A session selects one sport at creation. Start with statically linked modules registered by the application. Runtime plugin loading and third-party extension support are outside the current scope.

```text
Unreal host (WindSimUE)                  CLI / Python
  device input, world streaming            scripted input, analysis
  paragliding controls and visuals         paragliding calibration
                 |                          |
                 +--- versioned C API ------+
                              |
                 Session (clock, replay, snapshots)
                              |
                    Sport interface
                              |
                 sports/paragliding
                              |
             Read-only world queries
            terrain, wind, weather, site
```

| Owner | Responsibilities |
|---|---|
| Shared core | Fixed ticks, deterministic seeds, units and frames, numerical utilities, scenario loading, recording, replay and telemetry transport |
| World | Site coordinates, terrain contact surface, atmosphere, time-dependent queries and optional environmental data layers |
| Paragliding module | Wing and harness data, flight equations, contact response, controls, launch and landing states, incidents, instruments and scoring |
| Shared Unreal host | Rendering the world, OpenXR tracking, device events, menus, audio engine and snapshot interpolation |
| Paragliding presentation | Device bindings, camera attachment, canopy and line rendering, vario, wind sounds and flight UI |
| Offline tools | Shared site packaging and profiling, plus separate paragliding IGC import, polar fitting and flight comparisons |

**Dependency rule.** The application registers the sport and its presentation. The core and world compile without sport headers or Unreal. Modules depend on shared interfaces and never on another sport. Keep the integrator choice, internal substeps and forces in the module. Extract common physics only after two implementations demonstrate the same requirements.

#### Session contract

1. **Describe and validate.** A module declares a stable sport ID, schema versions for its equipment, controls and snapshots, required site layers and supported start modes. Validate the scenario before spawning. Report missing layers or incompatible equipment by name.
2. **Create and reset.** Supply the selected equipment, start state, seed and read-only world queries. Each module owns its mutable state. Reset restores the initial conditions without reloading the site.
3. **Step.** The host supplies tick-indexed commands in the selected sport's schema. The sport samples world values at positions and simulation times, advances one fixed tick and emits events. Device mappings stay outside physics.
4. **Present and replay.** Publish a common tick, reference pose and velocity plus a versioned sport payload. The sport presenter interprets details such as canopy sections. Record the sport ID, module version and schema versions alongside §4.3 inputs. Reject incompatible recordings with a clear explanation unless an explicit migration exists.

**How a second sport fits.** Add a module, equipment schema, site overlay, input bindings, presenter and tests. Register them in the host. A kitesurfing session requests a new wave sampler and a shoreline start. Only that session needs the water layer. Existing terrain, atmosphere, clock, replay and paragliding packages remain usable. A new environmental capability may require a new provider and site data.

**Architecture test.** In P0, build the core without paragliding and register a test-only drifting point that samples wind, accepts a distinct command and emits a pose. Check reset and replay, reject a missing layer and a mismatched recording, and verify that no wing, harness or launch data is needed. In P1 render the point with a simple marker through the same Unreal host. Keep this fixture out of production builds.

### 3.3 Full stack

| Layer | Technology |
|---|---|
| Engine | Unreal Engine 5.8 candidate, C++ |
| VR | OpenXR + Meta XR plugin, Quest 3/3S in PCVR |
| Terrain | Custom heightmaps from DEMs (see §5), optionally Cesium for Unreal |
| Simulation | libwindsim C++20, Eigen for linear algebra |
| Tools / pipeline | Python 3.13 managed with uv (locked environment), GDAL/rasterio, pyproj and pybind11 |
| Reference data | Analytic tests, independently measured polars and recorded manoeuvres. |
| Wind over terrain | WindNinja (diagnostic, fast) then OpenFOAM (CFD, high fidelity) |
| Airfoils | Measured section polars where available. Evaluate AeroSandbox for estimates. |
| Weather | Open-Meteo API (AROME, ICON-D2, GFS, ECMWF), Météo-France API, weather stations (OpenWindMap/Pioupiou, FFVL, Holfuy depending on licence) |
| Site data | FFVL (sites and stations), ParaglidingEarth, DHV, OpenStreetMap |
| Build / CI | Windows only: MSVC from Visual Studio 2026, CMake and Ninja for libwindsim, Unreal Build Tool. A local CI script on the workstation, with a hosted Windows runner optional. Git with Git LFS for assets |
| Development | AI coding agents (Claude Code, Codex, Antigravity) under one human owner. Rules in [AGENTS.md](../../AGENTS.md), workstation setup in [local-setup.md](../setup/local-setup.md) |
### 3.4 Dated software references

Checked **2026-12-18**. Dates below are upstream publication dates unless explicitly labelled. These versions are candidates for evaluation. Compatibility with the complete stack remains untested.

| Component and source | Date | Intended use |
|---|---|---|
| [Unreal Engine 5.8](https://www.unrealengine.com/news/unreal-engine-5-8-is-now-available) | 2026-06-23 | Test a packaged OpenXR build on Quest before selecting the patch version |
| [Cesium for Unreal 2.32.0](https://github.com/CesiumGS/cesium-unreal/releases/tag/v2.32.0) | 2026-12-01 | Optional streaming experiment. UE 5.8 assets are published. Base terrain stays local. |
| [Eigen 5.0.1](https://gitlab.com/libeigen/eigen/-/releases/5.0.1) | 2025-11-11, [development activity](https://gitlab.com/libeigen/eigen/-/commit/ac7b60a9) 2026-12-18 | Check compiler and UE integration before pinning this older stable release |
| [pybind11 3.1.0](https://github.com/pybind/pybind11/releases/tag/v3.1.0) | 2026-08-06 | Python bindings for headless tests |
| [GDAL 3.13.4](https://github.com/OSGeo/gdal/releases/tag/v3.13.4) and [Rasterio 1.5.2](https://pypi.org/project/rasterio/1.5.2/) | 2026-12-11 and 2026-09-30 respectively | Test the actual GDAL runtime loaded by Rasterio against a georeferenced fixture |
| [WindNinja 4.0.0](https://github.com/firelab/windninja/releases/tag/4.0.0) | 2026-08-31 | First offline ridge experiment |
| [OpenFOAM Foundation 14](https://openfoam.org/release/14/) | 2026-07-14 | Optional high-fidelity comparison in P6 |
| [AeroSandbox 4.2.10](https://pypi.org/project/aerosandbox/4.2.10/) | 2026-07-05 | Evaluate section estimates against measurements |
| [glidersim 2022.07.0a](https://github.com/pfheatwole/glidersim/releases/tag/v2022.07.0a) | 2022-07-10, [archived](https://github.com/pfheatwole/glidersim) 2025-05-16 | Historical only. Exclude from implementation, calibration, CI and runtime. |

**Before adoption and at each phase boundary**, check upstream support, release dates, archive status, licence and platform compatibility. Exclude archived or unsupported code. If a release is over 12 months old, document current maintenance evidence and compare alternatives before accepting it. Recent commits alone do not establish support. Pin the tested version and checksum with a reproduction command and review date. Apply this process to plugins, external executables and tools still awaiting version selection. See the [survey](open-source-survey.md) for additional candidates.

---

## 4. Physics models

### 4.1 Paraglider

Start with a rigid 6-DOF model. Evaluate an **8–9 DOF multi-body model** with a spring-damper joint between wing and pilot against measured handling. [Heatwole, *Parametric Paraglider Modeling*, 2022](https://digitalcommons.calpoly.edu/theses/2441/) provides background on geometry and apparent mass. Implement independently and test against §4.4. P3 keeps the rigid model with coordinated turns and a display-only pilot swing ([ADR-0015](../decisions/0015-coordinated-turns-and-descent-manoeuvres.md)). Spiral dive, full stall and spin run on the rigid model as *estimates* ([ADR-0016](../decisions/0016-spiral-stall-and-spin.md)). The two-body model is still needed for line twists and the relative motion of wing and pilot (P7).

- **Canopy split into N sections** (12 to 24) along the span, following the real arc (anhedral). Each section has:
  - an airfoil with **Cl/Cd/Cm polars** versus angle of attack and trailing-edge deflection (brake),
  - position, area, twist and rigging angle derived from geometry.
- **Lifting line / simplified vortex lattice** to capture induced drag, aspect-ratio effects and turning behaviour. Benchmark the complete solve including iterations and integration stages.
- **Apparent mass** (entrained air): essential for realistic paraglider pitch and roll.
- **Lines**: line drag (often 30–40 % of total drag), A/B/C/(D) lengths, speed bar changing the angle of incidence.
- **Pilot and harness**: mass, drag, **weight shift** (lateral CG movement, deforming the arc), seated/supine position.
- **Brakes**: differential trailing-edge deflection per section, with a distribution law (brakes act mostly near the tips).
- **Incidents** (P7): asymmetric / frontal collapses triggered by local negative angle of attack, "deflated" sections with degraded polars and progressive reopening; stall and spin via post-stall polars. The most empirical part, calibrated per EN class (A to D, CCC).
- **Inflation and take-off**: specific ground model (wing on the ground → rising → overhead), feet/ground contact, slope. High priority, as it is a highlight moment in VR.

### 4.2 Paragliding state and controls

The module owns the transition from ground handling through inflation, airborne flight and touchdown. An airborne scenario can skip launch. Brake travel, weight shift, speed bar, riser actions (inflation, big ears, B-stall) and the reserve belong to the paragliding command schema. Other sports can define entirely different states and commands.

### 4.3 Numerical integration
- Benchmark 500 and 1,000 Hz against a finer offline run with identical timed controls. Compare trajectory convergence, contact stability, peak line loads and p99 step time, including wind and collisions. At 1,000 Hz the worker has 1 ms per tick on average. Test RK4 for the canopy and semi-implicit integration with substeps for stiff lines.
- The host schedules whole ticks. The CLI and Unreal worker call the same core step. Map controls to ticks once. Record initial state, build, step, applied commands, site and wing hashes, weather snapshot and seeds for offline replay.
- Publish immutable snapshots for interpolated rendering. Keep headset viewing independent. Bound catch-up work and report overruns without changing the step. Compare state hashes at equal ticks headlessly and with 72 Hz, 90 Hz and deliberately stalled rendering.
- Sample terrain heights through the shared world interface. Visual streaming must never change collisions.

### 4.4 Parameterization from manufacturer data

**Wing sheet (JSON)** — paraglider example:
```json
{
  "id": "brand-model-size",
  "type": "paraglider",
  "class": "EN-B",
  "flat_area_m2": 22.5, "flat_span_m": 11.6, "flat_aspect_ratio": 5.95,
  "projected_area_m2": 19.4, "projected_span_m": 9.2,
  "cells": 54, "glider_weight_kg": 4.3,
  "takeoff_weight_min_kg": 75, "takeoff_weight_max_kg": 95,
  "line_lengths_m": { "A": 7.1, "B": 7.0, "C": 7.2 },
  "speed_bar_travel_mm": 150,
  "reference_performance": {
    "trim_speed_kmh": 38, "max_speed_kmh": 52,
    "min_sink_ms": 1.0, "max_glide": 10.2,
    "source": "manufacturer | independent test | EN report"
  },
  "archetype": "en-b-mid-ar"
}
```

**Calibration pipeline** (Python + libwindsim bindings):
1. Geometry (area, span, aspect ratio, cells, weight) generates a baseline physical model from an **archetype** (EN-A school, EN-B, EN-C, EN-D, CCC).
2. Reserve independent observations before optimization. For each value record source, measurement date, wing size, all-up mass, harness, air density, control travel, speed convention and uncertainty. Store provenance per metric alongside the sheet.
3. Fit drag, airfoil coefficients and brake efficiency only on the calibration subset. For trim speed, minimum sink, best glide and full-bar speed, report relative error separately against held-out observations. Mark missing or insufficiently precise metrics as estimates.
4. Test symmetric brake release, mirrored turns and weight shift. Compare roll response, turn rate, height loss and pitch recovery with recordings. Keep pilot feedback separate. An EN class alone cannot validate a manoeuvre.
5. Version the fitted sheet and fixtures. Run regression tests on every build.

Data sources: manufacturer spec sheets and manuals, EN/LTF test reports (Air Turquoise, DHV), published independent tests. No comprehensive open paraglider spec database was found (see survey): the project will likely need to **build and publish its own**.

**Trademarks**: using commercial names requires manufacturer agreement; ship generic models by default.

---

## 5. Real sites

### 5.1 Site database
- Sources: **FFVL API** (French flying sites and weather stations), **ParaglidingEarth** (worldwide), DHV (Germany/Alps), OpenStreetMap (land cover and obstacles). Check each source's licence before redistribution.
- An in-game **world map** shows available sites; a site is a downloadable "package".

#### Site priorities

| Site and role | Launch (latitude, longitude, elevation) | Landing | FFVL record updates |
|---|---|---|---|
| **La Romanière–Barres Rouges, Eyguières** — first build and permanent regression route | [1875](https://intranet.ffvl.fr/terrain/1875) · 43.7021, 4.9854 · 251 m | [Romanière 1876](https://intranet.ffvl.fr/terrain/1876) · 43.6958, 4.9867 · 109 m | Both 2026-11-30 |
| **Planfait / Annecy** — main site, default free flight and showcase | [1175](https://intranet.ffvl.fr/terrain/1175) · 45.8532, 6.2230 · 916 m | [Perroix 1157](https://intranet.ffvl.fr/terrain/1157) · 45.8487, 6.2142 · 553 m | Both 2026-10-20 |

Checked 2026-12-18. Match by ID and location. Exclude the separate [historic Romanière record 432](https://intranet.ffvl.fr/terrain/432) and [Planfait landing 1159](https://intranet.ffvl.fr/terrain/1159). The [Syride Barres Rouges page](https://www.syride.com/fr/sites/Romani%C3%A8re_Barres_Rouges) lists 260 m, 9 m above the FFVL launch value. Keep both readings with their sources. Verify the actual launch patch against the terrain model and local pilot feedback before placing the spawn. These are simulator reference points only.

At La Romanière, compare a direct descent with repeated ridge passes and a return to the landing field. Ask the regular local pilot to identify landmarks, expected lift and where the simulated flight first diverges from experience. At Planfait, test the larger terrain, lake views, thermal drift and approach to Perroix with independent local tracks. Keep the same wing and physics settings for the first comparison across sites.

### 5.2 Site format
```
sites/romaniere-barres-rouges/    # same layout for sites/annecy-planfait/
  site.json            # georeference, available layers, versions and provenance
  terrain/             # heightmap tiles (16-bit) + ortho + land cover
  landcover/           # vegetation, buildings (OSM), roughness, albedo
  wind/                # library of precomputed wind fields (§6.2)
  thermal/             # thermal source maps (§6.3)
  sports/paragliding/  # launches, landings, orientations, airspace and scenarios
```

The base package can load without any sport overlay. Each overlay references the base version and defines its own start points and rules. A site is selectable for a sport only when its required layers and overlay are present.

The manifest records origin, horizontal reference system, vertical datum, units, grid orientation and height convention. Use local east/north/up metres internally and convert at the Unreal boundary. A wind from north moves south. Keep collision heights resident along the route, flag the site boundary and pause before entering missing data. Declare collision geometry for obstacles near approaches.

Check launch, landing and a tile seam against known coordinates. Changing visual detail must preserve clearance and sampled lift. Record each dataset's edition, acquisition date, licence and checksum in the package.

### 5.3 Automated site generation pipeline

**Built (2026-12-24).** One definition file and `build_site` produce a site at a fixed level of detail: 5.2 km square, IGN LiDAR HD ground and measured plants, BD ORTHO 20 cm, 4033² landscape, with an automated detail check ([adding a site](../setup/adding-a-site.md), [ADR-0018](../decisions/0018-site-level-of-detail.md)). Mainland France only. This covers steps 1–3 near the site, the plants of step 5 and part of step 7. Still to do: coarse far terrain, other countries, ESA/Corine/OSM land cover and obstacles, buildings, batch aerology, runtime site packaging. The full pipeline stays the target:

1. **Selection** of the area (e.g. 30 × 30 km around Planfait) from the site coordinates.
2. **Terrain**: IGN RGE ALTI 1–5 m (France, open), swissALTI3D, otherwise Copernicus DEM GLO-30. Multi-resolution: fine near the site, coarse far away.
3. **Texture**: orthophotos (IGN BD ORTHO open data, or other sources per country), colour-corrected.
4. **Land cover**: ESA WorldCover / Corine Land Cover + OSM (forests, buildings, roads, power lines — major obstacles for paragliding).
5. **Procedural population** in Unreal (PCG): trees, rocks, generic buildings from masks. No manual modelling except iconic take-offs/landings.
6. **Aerology computation** (§6.2–6.3) in batch.
7. **Packaging** and automated tests (spawn at take-off, scripted flight, performance).

Cesium + Google Photorealistic 3D Tiles option: visually superb, but **streaming only** (no caching or redistribution allowed, API cost, heavy VR rendering). Possibly a "sightseeing" mode, not the foundation. The foundation is the in-house pipeline, controlled and performant.

### 5.4 Recorded flights and comparison

**Start with local IGC files.** [Syride support](https://www.syride.com/fr/support/) describes the IGC copy saved during instrument transfer. [XCTrack](https://xctrack.org/Privacy.html) records IGC tracklogs and supports voluntary upload to XContest. Accept authorized IGC exports from other logbooks through the same importer. Sources checked 2026-12-18. Public profiles and site pages help locate flights. The first build needs no login, scraping or live service.

1. Select flights with the pilot. Start with a short descent and a ridge-soaring session on different days, then reserve a separate day for evaluation. Record wing, size, all-up mass and pilot notes when known. Keep identifying information and original tracks outside published site packages.
2. Read UTC fixes, validity flags, coordinates, GPS and pressure altitude separately. Flag gaps and jumps, handle midnight rollover and document altitude corrections. Group duplicate recordings of the same flight across devices before splitting by day.
3. Match launch and landing independently using position, elevation and pilot confirmation. Allow top-landings, alternate landings and incomplete tracks. Convert to the site frame (§5.2). Pair each flight with dated weather and station observations when available, preserving missing values.
4. Offer a recorded path overlay with synchronized elapsed time, altitude and climb history. Let the player pause at a landmark and compare ridge passes, circling drift and arrival height. A recorded track drives a visual reference only. The simulated wing flies from its own controls.
5. Compare time spent near the ridge, net height change per pass and climb locations on held-out days under comparable conditions. Report coverage and uncertainty. GPS ground speed includes wind, and observed climb combines air motion with wing sink. Track logs alone cannot establish the wing polar, control inputs or exact wind field. Keep §4.4 validation independent.

**Many tracks** (P3T). Tracks from several pilots give the site's thermals and routes. They need permission from the source and consent, stay in `%WINDSIM_PRIVATE%`, and only aggregates leave it ([sources and rules](../implementation/paragliding/p3t-thermals-and-routes.md#where-the-tracks-can-come-from)).

**Acceptance test.** Import one Syride and one XCTrack recording offline, verify time, altitude channels and map alignment against their original viewers, and confirm the overlay leaves simulation replay hashes unchanged. Use synthetic fixtures for automated tests unless redistribution is authorized.

---

## 6. Aerology

### 6.1 Principle: precompute the heavy parts, combine in real time
Wind at a point and time = **mean wind field over terrain** (precomputed) + **thermals** (procedural) + **turbulence** (stochastic, calibrated) + **gusts** (time series).

### 6.2 Mean wind field over terrain
- Start with two adjacent directions at one speed and stability. Reserve a midpoint solve to check interpolated vertical velocity and lift sign along windward, crest and lee transects. Test the 360° wrap and tile seams. Compare with local observations separately.
- Level 1: test WindNinja in P0. Its [4.0.0 CLI](https://github.com/firelab/windninja/blob/4.0.0/src/ninja/cli.cpp) documents that momentum VTK output uses a mass-solver mesh. Check axes, elevations and vertical velocities against the original case before building the importer.
- Level 2 (high fidelity, P6): **OpenFOAM** RANS to capture separation, rotors and lee zones; hours per case in batch (cloud possible).
- Storage: compressed 3D grids (25–50 m near terrain, coarser aloft), loaded as 3D textures (GPU, visualization) and sparse grids (CPU, physics).
- Runtime: trilinear spatial **interpolation** + interpolation between library cases according to current weather.
- Effects to reproduce: ridge lift, acceleration through passes, venturi, near-ground gradient, lee-side rotor, slope breeze.

**Scaling decision.** The proposed 16 directions × 4–6 speeds × 2–3 stabilities imply 128–288 solves. At an illustrative two minutes each that takes 4 h 16 min to 9 h 36 min serially. A uniform 30 km square at 50 m spacing with 20 layers and three 16-bit components consumes about 43 MB per case, or 5.5–12.4 GB uncompressed per site. Measure elapsed time, worker count, CPU-hours, download size, peak resident memory and sampling latency before expanding the library. Ship only tested conditions and label out-of-range weather instead of silently extrapolating.

### 6.3 Thermals
- **Thermal potential map** per site: insolation (sun position, slope, aspect, cast shadows), ground type (rock, field, forest, water), humidity, trigger points (ridges, slope breaks, contrasts).
- **Life cycle**: bubbles and columns spawned dynamically at trigger points, drifted by the wind, with lifetime, strength and diameter tied to weather (lapse rate, convective boundary layer height).
- **Column model**: Allen-type updraft profile (rising core + sinking ring), wind-induced lean, turbulence at the edges.
- **Ceiling and clouds**: cumulus base computed (temperature/dew point), volumetric cumulus generated on top of active thermals — a key visual cue for the pilot.
- **Observed thermals** (P3T): recorded flights give each site's usual trigger points, column shape, strength and hours. The terrain potential map covers places without flights ([plan](../implementation/paragliding/p3t-thermals-and-routes.md)).
- **Breezes**: valley/anabatic breeze in the afternoon, sea breeze at coastal sites (driven by land/sea temperature difference).

### 6.4 Turbulence and gusts
- Wind queries depend on position, simulation time and recorded seeds. Advance stochastic processes independently of sampling order. Turning on debug arrows must leave replay hashes unchanged.
- Background turbulence: **Dryden / von Kármán** spectral model, intensity driven by roughness, stability and altitude.
- Orographic turbulence: intensity taken from CFD fields (turbulent kinetic energy) → genuinely dangerous lee zones.
- Gusts: realistic time series (gust factor, period) fitted to the spot's station measurements.

### 6.5 Difficulty modes
Two independent settings: **predictability** (which thermals exist and when) and **intensity** (climb, sink, turbulence, gusts, rotors). Presets: *Stable* (main thermals always on, for learning routes), *Vivant*, *Engagé* and *Aléatoire*. A seed fixes the day, so every mode replays exactly. Details in the [P3T plan](../implementation/paragliding/p3t-thermals-and-routes.md#difficulty-modes).

### 6.6 Real weather
- **Retrieval**: Open-Meteo (AROME 1.3 km / ICON-D2 / ECMWF / GFS), hourly wind at multiple levels, temperature, humidity, cloud cover, CAPE, boundary-layer height; vertical profiles (pseudo-soundings) for thermals.
- **Downscaling**: synoptic model wind → selection and weighting of the site's library cases → adjustment from nearby stations when available (simple assimilation). Store provider, model run, valid time, retrieval timestamp and input hash for each snapshot.
- **Modes**:
  - *Today's weather* (live or forecast up to D+2),
  - *Replay a past day* (archives),
  - per-site climatological *scenarios* ("spring thermal day", "strong north wind", "Annecy valley breeze"),
  - *Sandbox* (manual settings).
- Offline operation: scenarios ship with the game; real weather is an online bonus.

---

## 7. VR and controls

### 7.1 Paragliding
| Control | Controllers (recommended) | Bare hands (hand tracking) | Peripheral |
|---|---|---|---|
| Brakes | Hands holding virtual toggles, travel measured from controller position, rising vibration as feedback | Closed fists = toggles, travel measured | Real toggles on bungees/actuators + sensors |
| Weight shift | Stick baseline, optional calibrated headset lean | Calibrated lean | Harness on a platform / load sensors |
| Speed bar | Trigger or pedal | Gesture | Real pedal |
| A / rear risers (inflation) | Grab virtual risers | Same | — |
| Big ears, B-stall | Grip both risers above the eyes and pull down, with both triggers for the B-risers | Same | — |
| Reserve | Grip the red handle on the right of the harness and pull it away | Same | Real handle |

Hand tracking has no force feedback: brake pressure (essential information in paragliding) is conveyed through vibration, wind sound and visual canopy deformation. Controllers are therefore the reference mode; hand tracking stays optional.

### 7.2 Input mapping

The host timestamps device events. The active sport maps them to calibrated commands before recording. Switching from gamepad to VR leaves the command schema unchanged. Test replay with no connected input devices.

### 7.3 Comfort and motion sickness
- Measure comfort during launch, turns and landing with seated pilots.
- Options: dynamic vignette, optional stabilized horizon, reduced camera shake, seated mode, 72/90/120 Hz.
- Flat-screen mode (PC without headset) with gamepad / joystick / HOTAS, also useful for development.

---

## 8. Performance — design rules

1. Physics on a dedicated fixed-step thread, interpolated rendering.
2. No heavy aerology computation at runtime: everything is precomputed or lightweight procedural.
3. Tile-based world streaming (World Partition), aggressive LOD beyond 5 km, impostors for distant forests.
4. Volumetric clouds: fixed budget, adjustable quality, temporal reuse.
5. Profile a scripted route on named hardware with fixed headset, connection, resolution and quality settings. Report p99 CPU/GPU times, missed frames and reprojection separately for 90 Hz and 72 Hz. Establish regression limits on a dedicated runner. The development workstation has an RTX 5080, faster than the RTX 4070/5070 target, so its results show compatibility only. Confirm the target on a target-class GPU before P2 sign-off.
6. Quality profiles: "VR comfort", "VR quality", "flat screen".

---

## 9. Development plan by phase

### Progress

As of 2026-12-27. Engineering progress and validation are separate. Exit labels are *pass*, *fail* or *pending evidence*. Task detail is in the [stage status boards](../implementation/paragliding/README.md). No handling, aerology or performance value is validated by a pilot, a recorded track or a target-class GPU yet.

| Stage | Covered | Not covered | Exit |
|---|---|---|---|
| **P0** | Deterministic core, C API, CLI, replay, sport boundary fixture, local CI, IGN terrain, IGC parser, three WindNinja solves, UE project and Quest 3 display | Pilot meeting, authorized IGC tracks and viewer comparison, clean-checkout test, exit report | pending evidence |
| **P1** | Desktop ridge flight, landing, restart, vario and wind audio, path overlay | Canopy sections and apparent mass were not needed to close | *pass*, closed by the owner 2026-12-20 ([exit report](../reports/p1/exit-report.md)) |
| **P2** | Inflation and launch, landing, Quest 3 controls, comfort options, 72/90 Hz profiles, desktop package | Comfort and handling reports from 2–3 pilots, VR frame timing and reprojection, RTX 4070/5070 check, independent verification | pending evidence |
| **P3** | Gusts and wind shifts, rising thermals in columns, turbulence, surface layer, lee rotors (synthetic wind only), streamlines and aerology menu with a switch per effect, directional wind library, windsocks that follow the wind, five weather presets, three of them as scenario files | Comparison with flight days, Planfait tracks and patch, exit report | not met |
| **P3T** | Track import and thermal tools (proven on synthetic flights only), terrain thermals, four difficulty modes, cumulus that follow thermals, three routes with completion | Thermals from real flights, prediction report, source permissions, pilot check | pending evidence |
| **P4** | Restart; site pipeline for any mainland French site; Planfait / Annecy with the whole lake, streamed forest, site and launch choice, scenarios and two tours of the lake ([ADR-0022](../decisions/0022-large-sites-and-site-choice.md)); terrain wind and lake breeze ([ADR-0026](../decisions/0026-lake-and-slope-breeze.md)); guided flight, feedback form, trace and standalone package ([ADR-0027](../decisions/0027-flight-trace-and-standalone-package.md)); Moustiers and Aiguines ([ADR-0023](../decisions/0023-sites-with-several-launches.md)); map menu, page for each site and controllers page ([ADR-0028](../decisions/0028-map-first-menus-and-latched-ears.md)); French and English ([ADR-0029](../decisions/0029-french-and-english.md)) | Local pilot, comparison with consented tracks, external tester on a clean machine, headset check | in review |
| **P5** | — | All | not started |
| **P6** | — | Live weather, breezes, OpenFOAM | not started |
| **P7** | Early: big ears, B-stall, reserve, spiral, stall and spin; a second wing sheet (*estimates*, unvalidated) | Wing validation, naming permission, sizes, two-body model, collapses with cravats, line twists, pilot review | started early |
| **P8** | Early: chase view, GPS-vario instrument, audio vario | Progression, waypoints, task import, competition, IGC export, spatial audio | started early |
| **P9** | — | All | not started |
| **Phase 2** (K0–K3) | — | All. Only the sport boundary it relies on is tested | not started |

Added during P3 beyond its plan: LiDAR HD terrain and measured plants, MetaHuman-bodied pilots, coordinated turns, detailed canopy, risers and harness, landing run and crash, VR flight menu, headset-loss handling.

### Phase 1 — Paragliding

P0–P4 lead to the two-site alpha. Keep La Romanière as the regression route when Planfait becomes the default. **P5 is the paragliding release and the starting point for Phase 2.** P6–P9 remain optional improvements and do not delay kitesurfing.

#### Paragliding alpha milestones and timing

| Stage | What can be tested | Cumulative weeks |
|---|---|---|
| P0 | Headless flight, terrain and track alignment | 3–4 |
| P1 | Desktop ridge flight at La Romanière | 9–12 |
| P2 | Launch to landing in PCVR at La Romanière | 15–20 |
| P3 | Local lift and thermal scenarios checked against separate flight days | 21–28 |
| P4 | External paragliding alpha at both sites, Planfait by default | 27–36 |

These are arithmetic sums of the initial planning ranges, assuming sequential work and timely access to hardware, tracks and pilots. Development is done by AI coding agents under one human owner (§11), so calendar time depends mostly on owner review, headset sessions, pilot meetings and external data, rather than on coding effort. Re-estimate after P0 and the first desktop flight using measured agent sessions, elapsed time and owner hours. The ranges exclude post-alpha work. If evidence is missing, publish the playable milestone with its validation status clearly marked and keep the affected test open.

#### P0 — Prove the inputs at La Romanière (3–4 weeks)

- Verify the sport boundary with the headless test fixture (§3.2).
- Set up CMake, CI and a headless fixed-step runner. Check trim, sink, mirrored turns, uniform wind and replay with a simple rigid 6-DOF model. Compare integration rates (§4.3).
- Build a small georeferenced heightmap including the ridge and landing field. Plot an authorized IGC flight on it (§5.4). Check both endpoints and the launch elevation discrepancy with the local pilot. Reserve a different day for evaluation. Use a synthetic track to test the importer if recordings are pending.
- Run the three ridge solves (§6.2). Inspect vertical velocity on a transect and record cost. Independently package a minimal UE desktop scene and check that OpenXR starts on the target headset.
- **Exit** — Reproduce the headless trace and terrain plot from a clean checkout. Record timing, wind import status and headset compatibility. If the solver is delayed, provide an explicitly synthetic ridge field for P1. Keep measured-site validation pending.

#### P1 — First desktop flight at La Romanière (6–8 weeks)

- Build the minimal WindSimUE adapter and verify the test marker (§3.2). Render the terrain, interpolate snapshots and connect gamepad brakes and weight shift. Use the same heightmap for ground contact. Add a simple runtime sampler for one fixed ridge field and a switch to uniform wind.
- Fly one generic wing from an airborne start. Add vario, wind audio, restart, a recorded path overlay and a trace of airspeed, vertical wind, sink and controls. Compare a glide to the landing field with repeated ridge passes.
- Test brake release, turn entry and recovery with the local pilot. Add canopy sections, apparent mass or pilot coupling in measured increments where the handling tests show a gap. Rerun convergence and timing after each change. Keep the 8–9 DOF model (§4.1) as a candidate.
- **Exit** — A pilot can fly, land and restart without developer intervention. The ridge case produces a repeatable height gain relative to uniform wind on the same scripted pass. The overlay leaves replay hashes unchanged. Record handling feedback and independent polar errors where available.

#### P2 — Launch and PCVR at La Romanière (6–8 weeks)

- Add simplified inflation, ground contact and launch on desktop first. Reuse the route, controls and simulation in VR. Add canopy and line visuals, controller brakes, stick weight shift and optional calibrated lean.
- Test looking around without steering, controller tracking loss and recentering. Compare the same scripted route at 90 Hz and 72 Hz using §8. Collect comfort and handling reports from 2–3 pilots.
- **Exit** — Complete launch, ridge passes and landing on desktop and Quest 3. Record frame timing and reprojection separately for each profile. Keep the 90 Hz target open if only the comfort profile passes.

#### P3 — Validate local aerology (6–8 weeks)

- Expand the fixed field to a small directional library. Test interpolation and seams, then add procedural thermals, cloud cues and turbulence one at a time. Include field visualization and individual effect switches.
- Match flight days to recorded weather or manually documented conditions. Compare height change per pass, climb locations and time near the ridge on reserved days (§5.4). Record day count, uncertainty and local pilot disagreements. Keep the fixed scenario as a regression test.
- Prepare the Planfait terrain patch and independent tracks. Verify that changing site packages requires no edits to the wing model.
- **Exit** — Replay the local scenarios offline and publish the comparison report. Identify which conditions have support from observations. A synthetic ridge alone cannot pass the site validation test.

#### P3T — Site thermals, routes and difficulty modes

Added 2026-12-24, agent tasks in review. Not estimated in the timing table above. [Stage plan](../implementation/paragliding/p3t-thermals-and-routes.md).

- Derive the site's thermals (trigger points, 3D columns, strength) from recorded flights and the terrain.
- Propose routes from level 1 (ridge and landing) to cross-country, with turnpoints and completion.
- Offer the difficulty modes of §6.5.
- **Exit** — At La Romanière: a thermal map with stated evidence, three routes of different levels and four modes in the packaged build.

#### P4 — Planfait / Annecy and external paragliding alpha (6–8 weeks)

- Rebuild the site package for Planfait using the same pipeline and wing. Check larger terrain streaming, lake views, thermal drift and the approach to Perroix. Compare with local tracks and rerun La Romanière.
- Package two offline sites, one wing, fixed scenarios, a site selector, control setup, free flight, a guided first route, restart and replay. Include a short feedback form and an exportable diagnostic trace. Keep private tracks out of the build.
- **Exit** — An external tester on a clean machine can launch the packaged build, complete Planfait–Perroix, switch to La Romanière and replay a flight without developer help or a network connection. Make Planfait the default after the route test and local comparison. Report desktop and VR results separately.
- **Expansion decision** — Measure both site build budgets (§1.2). Before expanding to ten sites, resolve overruns and automate the remaining manual steps (§5.3). Add bulk imports, procedural detail, a world map and downloadable packages as the catalogue grows.

#### P5 — Paragliding release

- Resolve alpha blockers, document supported conditions and hardware, and test installation, updates and offline use on the chosen PC distribution channel.
- **Exit** — On a clean installation, complete both site routes, replay a saved session, and confirm the build contains only the paragliding module and its required data. Run the independent module checks in CI before release.

#### P6 — Live weather and higher-fidelity aerology

- Introduce one weather provider, timestamped offline snapshots and station comparisons. Compare against a simple baseline on held-out days using wind vector error and coverage. Set acceptance thresholds before evaluation.
- **Exit** — Replay a downloaded day offline, demonstrate fallback on missing data and report errors against the baseline. Add providers, valley and sea breezes or OpenFOAM where comparisons justify the cost.

#### P7 — Wing catalogue and incidents

- Validate a second wing independently before scaling calibration. Seek manufacturer permissions before naming products. The longer-term target is 20+ paragliders.
- **Separate incident test** — Reproduce collapse, stall, spin, simplified cravat and reserve scenarios in scripted runs. Review each with experienced pilots and document uncertainty before offering a manoeuvre mode. Catalogue work can proceed independently.
- **Done early in P3:** big ears, B-stall, reserve, spiral dive, full stall and spin as *estimates*. Still to do: two-body model, cravats, line twists, reserve faults, pilot review.
- **Wing sizes** — Offer S, M and L with their own area and weight range, and warn when the all-up mass is outside that range.

#### P8 — Extended game modes

- Basic turnpoints, route completion and a first set of challenges come in P3T.
- Build on alpha free flight with guided progression, cross-country waypoints, challenges, competition, GPS, anemometer, IGC export, external camera, spatial audio and optional peripherals.
- **Task import** — Load competition tasks made in other tools, such as XCTrack files, with turnpoint cylinders, start gate and goal. Show the next turnpoint and distance on the vario.
- **First playable test** — A tester completes a waypoint task, reviews the replay and opens the exported track in an independent viewer.

#### P9 — Longer-term platform options

- Evaluate multiplayer synchronization under latency and packet loss, standalone Quest feasibility and community site tools as separate proposals. Each needs its own prototype and performance budget.

### Phase 2 — Kitesurfing

Start after P5 with one spot, one kite and one board. Reuse the world, wind, site tooling, fixed ticks, replay, desktop and OpenXR hosts. Keep kite physics, bar controls, rider, board and scoring in the kitesurfing module. Add water as an optional world service. Estimate the remaining work after K0 measures stability and runtime cost.

#### K0 — Kite and line physics

- Recheck [KiteModels.jl 0.13.2](https://github.com/OpenSourceAWE/KiteModels.jl/releases/tag/v0.13.2) (2026-10-29) as an offline reference for isolated tether tests. Use a fixed harness and uniform wind before coupling the rider.
- **Exit** — Reproduce steering, depower and release from recorded commands. Compare line tension and kite trajectory at progressively smaller steps and demonstrate real-time performance.

#### K1 — First desktop ride

- Select a coastal site with a local rider. Add a shoreline overlay, water depth and a flat-water sampler. Couple the kite to a rider and board with planing lift and edge resistance.
- **Exit** — A tester can waterstart, steer, ride upwind on both tacks, fall and relaunch. Verify upwind progress from the recorded track.

#### K2 — Waves, local wind and PCVR

- Drive visible waves and board contact from the same wave model. Add gusts, two-handed bar controls, tracking-loss handling and seated comfort options.
- **Exit** — Compare a repeatable route on desktop and PCVR. Record rider feedback, replay consistency, frame timing and comfort before expanding to jumps and more equipment.

#### K3 — Two-sport release

- Package both sports with separate equipment, controls and site selection. Explain missing site capabilities before starting a session.
- **Exit** — Complete a coastal ride and both paragliding routes on a clean installation. Check that the paragliding-only build still runs without water data or kite dependencies. Test P5 recordings against the replay compatibility rules in §3.2.

---

## 10. Main risks

| Risk | Impact | Mitigation |
|---|---|---|
| Flight tracks not licensed for reuse | High | Own and consented tracks first, written permission for platforms, no scraping (P3T) |
| Sport-specific assumptions spread into the core | High | Build the core independently and run the test module through simulation, replay and presentation (§3.2) |

| VR motion sickness | High | Test comfort in P2 and measure 90 Hz and 72 Hz profiles separately |
| Insufficient manufacturer data | Medium | Archetypes + calibration + pilot validation; generic models; build an open wing database |
| Licences (Google 3D Tiles, weather sources, site databases, trademarks, reused open-source code) | Medium | Legal review of each source before integration; prefer open data (IGN, Copernicus, OSM, Open-Meteo); check licence of every reused repository |
| CFD compute cost | Medium | WindNinja first, OpenFOAM only for flagship sites, occasional cloud compute |
| Unstable kite and board coupling | High | Verify tether convergence in K0 and flat-water handling in K1 before adding waves |
| Scope creep | High | Keep additional sports outside the paragliding release plan |
| Perceived realism ≠ physical realism | Medium | Panel of paraglider pilots from P1 |

---

## 11. Development with AI coding agents

All development is done by AI coding agents (Claude Code, Codex, Antigravity) on one local Windows workstation, under one human owner. [AGENTS.md](../../AGENTS.md) defines the environment, process, privacy rules and definition of done for every agent. [local-setup.md](../setup/local-setup.md) lists the tools to install.

- **Agents** write code, tests, scripts, reports and decision records, run builds and data pipelines, and review each other's work. A change is reviewed by a different agent from the one that wrote it.
- **The owner** installs software that needs administrator rights, meets pilots, collects tracks and consent, wears the headset, approves licences and anything that leaves the machine, and merges every change.
- **Agents never mark a check as passed** when it needs a person: headset comfort and tracking, handling, pilot confirmation, licence approval. They prepare it and hand over.
- **Measure the process.** For each stage, record the agents and model versions used, sessions, elapsed time, owner hours, corrections needed and tests passed. Use these numbers for the next estimate. A pilot must still assess headset comfort and handling.

---

## 12. Immediate next steps

1. Owner: fly the pending Quest 3 checklists ([P3 board](../implementation/paragliding/p3-status.md#human-steps-pending-owner)) and record comfort and handling.
2. Owner: meet the local pilot and collect authorized IGC tracks (`P0-X1`, `P0-X2`). They block P0, P2 and P3 evidence.
3. Finish P3: directional wind library (`P3-A1`), per-effect switches (`P3-B1`), moving wind cues (`P3-B2`), scenario files (`P3-C1`).
4. Owner: fly Planfait and a tour of the lake, and collect a local pilot's opinion ([P4 board](../implementation/paragliding/p4-status.md#human-steps-pending-owner)).
5. Run the P0 clean-checkout test and confirm the frame rate target on an RTX 4070/5070.
