# P3 — Dynamic & Local Aerology

Stage plan for **P3** of the [general design](../../design/general-design.md#p3--validate-local-aerology-68-weeks).
This draft prepares the transition from P2 (static/slowly varying training breeze and single cycling thermal) to a living, realistic, deterministic aerology model.

> [!NOTE]
> All synthetic values (gust periods, turbulence amplitudes, thermal lifetimes, eddy intensities) must be marked as *estimate* until validated against independent site observations and authorized IGC tracks in `%WINDSIM_PRIVATE%`.

## Goals

1. **Living, time-varying air mass** — eliminate the "on rails / static" feel with deterministic gusts, shifting wind direction, advected eddies, and thermal birth/maturity/decay cycles.
2. **Spatial realism over terrain** — directional wind library interpolation (seam-free across directions), ridge lift that responds dynamically to wind shifts, lee-side rotors, and thermal edge shear.
3. **Readable visual & audio cues** — cloud puffs / cumulus markers aligned with active thermals, dust/wind streaks/streamers responding to real-time gusts, and vario/wind audio cues reacting to gusts and shear.
4. **Full determinism & replayability** — every gust, eddy, and thermal pulse derives strictly from `t = tick × dt` and seeded counter-based streams ([AGENTS.md §10](../../../AGENTS.md#10-determinism-rules-always)).

## Current Baseline (Already in Working Tree)

The following building blocks exist in `libwindsim/world/src/wind.cpp` and `wind.hpp`:

- `SyntheticSoaringWind` with opt-in P3 extensions (legacy P2 path preserved when flags are off):
  - `compute_diurnal_aerology_factor(time_of_day_hours)` solar insolation curve
  - Multi-thermal constellation driven by `airmass_instability`
  - `wind_coupled_thermal_lean` (dynamic thermal tilt from breeze vs core updraft)
  - `turbulence_enabled` / `turbulence_scale` (thermal edge shear, thermal lee wakes, terrain rotors)
  - `deterministic_eddy_3d` (incommensurate advected 3D spatial harmonics)
  - `gusts_enabled` / `gust_factor` / `wind_direction_shift_deg` / `gust_cycle_s` (deterministic multi-harmonic gusts, wind-direction shifts, and thermal core wandering — *estimate*)
  - Background Dryden-like eddies everywhere when `turbulence_enabled` is on (*estimate*)
  - Smooth thermal surface-layer ramp over the first `35 m AGL` when terrain is present (resolves P2 follow-up)
- Collapse/surge feedback wired into `ParagliderSport` snapshot payload v2 (`collapse_left`, `collapse_right`, `canopy_surge_rad`, `turbulence_intensity`, `turbulence_zone`).
- C API (`windsim_capi.cpp`) and Unreal host (`WindSimSessionAdapter.cpp`) wired to enable `gusts_enabled` alongside `turbulence_enabled`.

## Coverage (2026-12-24)

| Workstream | State |
|---|---|
| A1 directional library | 17 WindNinja solves, blended at run time ([ADR-0020](../../decisions/0020-site-thermals-difficulty-and-routes.md)). In review |
| A2 gusts, A4 turbulence | Implemented (*estimates*), in review. Lee rotors act on the synthetic wind only |
| A3 thermals | Rising parcels and columns ([ADR-0017](../../decisions/0017-surface-layer-columns-rotors-and-flight-end.md)). Births, lives and ends in the thermal modes ([P3T](p3t-thermals-and-routes.md)). Pilot calibration pending |
| B1 visualization | Overlay, streamlines, aerology menu and one switch per effect. In review |
| B2 visual cues | Windsocks follow the wind. Cumulus follow their thermal in the thermal modes and stay fixed in the Libre mode |
| C1 presets | Five in-game presets, three of them also scenario files. In review |
| D1 validation | Pending pilot and IGC tracks |
| Planfait preparation | Pipeline ready ([adding a site](../../setup/adding-a-site.md)). Patch and tracks not prepared |

## Proposed P3 Workstreams

| ID | Task | By | Depends on | Size | Done when |
|---|---|---|---|---|---|
| **P3-A1** | Directional wind library & seam-free interpolation | A | P2 exit | M | Grid library interpolates smoothly across wind directions with zero discontinuities and unit tests |
| **P3-A2** | Dynamic gust & wind-shift time series | A | P3-A1 | S | Seeded gusts (speed + direction oscillation, gust factor, period) modulate `WorldQuery::wind` deterministically; replay hashes match |
| **P3-A3** | Convective thermal lifecycle (spawn, rise, drift, decay) | A | P3-A2 | M | Bubbles/columns detach from trigger points, drift downwind, include sinking ring + edge turbulence, and cycle realistically with time |
| **P3-A4** | Dryden / von Kármán background turbulence & surface layer | A | P3-A2 | M | Spectral turbulence scales with roughness, instability, and AGL (fixes full-strength thermal down to ground from P2 follow-ups) |
| **P3-B1** | Aerology visualization & per-effect toggles | A | P3-A3, P3-A4 | M | Pilot menu exposes toggles for gusts, thermals, turbulence, and rotors; 3D overlay renders live advecting flow/gusts and active thermal columns |
| **P3-B2** | Visual cues: thermal cumulus & moving wind indicators | A | P3-A3 | M | Cloud puffs form at active thermal tops and fade as thermals decay; ground wind indicators respond live to gusts |
| **P3-C1** | Scenario presets ("Calm morning", "Dynamic spring thermal", "Strong windy ridge") | A | P3-A2..A4 | S | Three deterministic P3 scenarios load cleanly from intro screen and CLI with documented *estimate* labels |
| **P3-D1** | Local pilot validation & synthetic vs IGC comparison | A→O | P3-B1, P3-C1 | M | Owner/pilot checklist completed on desktop and Quest 3; comparison notes recorded (private tracks stay in `%WINDSIM_PRIVATE%`) |

## Decisions Required Before Implementation

- **Gust parameterization**: confirm default gust factor and dominant period range for La Romanière synthetic scenarios (documented as *estimate* until local weather-station fitting in P3/P6).
- **Turbulence safety default**: keep rotor/collapse severity configurable from the pilot menu (e.g. *doux / réaliste / engagé*) so learners can fly calm or dynamic air.
- **Thermal cloud cue budget in VR**: verify no Lumen / ray tracing impact and keep frame times within Quest 3 72/90 Hz budget.
