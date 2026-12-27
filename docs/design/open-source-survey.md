# Open-Source Survey — Existing Building Blocks

> Reviewed 2026-12-18. The [general design §3.4](general-design.md#34-dated-software-references) records candidate versions and the checks required before reuse. Dates here distinguish published releases from development activity.

Related: [general-design.md](general-design.md)

---

## 1. Summary

| Need | Best candidate | Reuse mode |
|---|---|---|
| Paraglider flight dynamics | Independent C++ implementation | Use measured flight data and analytic checks |
| Wing geometry | Heatwole (2022), OpenGlider (2024 release) | Research only |
| Kite and tether | KiteModels.jl (2026-10-29) | Phase 2, K0 — offline tether comparison |
| Wind over terrain | WindNinja (2026-08-31) | Benchmark the offline CLI |
| Wing data | No comprehensive source identified in this survey | Record per-metric provenance and measurement date |

---

## 2. Paraglider physics

### glidersim — github.com/pfheatwole/glidersim
- Python library for paraglider flight dynamics modelling and simulation, on PyPI as `pfh.glidersim`. MIT licence; built on NumPy, SciPy and Numba.
- Models gliders as systems of differential equations; provides **6-DOF and 9-DOF** dynamics classes and a `simulate` function producing state trajectories; a rudimentary flight simulator is included.
- Novel parametric wing geometry model; paraglider component models **parameterized from basic technical data**; accounts for **apparent mass**.
- Validation: canopy aerodynamics compared with wind-tunnel measurements; dynamics of a commercial paraglider compared with basic flight-test data.
- [Heatwole, *Parametric Paraglider Modeling* (2022)](https://digitalcommons.calpoly.edu/theses/2441/) is the historical geometry reference.
- [Release 2022.07.0a](https://github.com/pfheatwole/glidersim/releases/tag/v2022.07.0a) appeared 2022-07-10. The [repository](https://github.com/pfheatwole/glidersim) was archived 2025-05-16. Exclude its code from the project, including tests and calibration.

### OpenGlider — github.com/booya-at/OpenGlider
- Open-source paraglider **design** software (described as work in progress), also on PyPI.
- Not a flight simulator, but useful for canopy geometry (ribs, cells, arc, line plans) and to generate realistic canopy meshes and section layouts for rendering and the multi-section model.
- [Release 0.8.1](https://github.com/booya-at/OpenGlider/releases/tag/0.8.1) dates to 2024-12-01. A [commit](https://github.com/booya-at/OpenGlider/commit/ccdb7bf78b) dated 2026-02-06 shows later activity. Keep as a design reference pending a support and licence review.

---

## 3. Kite physics

### KiteModels.jl — github.com/OpenSourceAWE/KiteModels.jl (formerly ufechner7/KiteModels.jl)
- Kite and tether models for simulating kite power systems (airborne wind energy). Models KPS3 (one-point kite) and KPS4 (four-point kite) with segmented tethers; a ram-air kite model is documented in recent versions.
- Ecosystem: KiteControllers.jl, KiteViewers.jl, WinchModels.jl, AtmosphericModels.jl, KitePodModels.jl, bundled as KiteSimulators.jl.
- Julia, research oriented, built for power generation (winch, long tethers), not for a kitesurfer with a board. No water/board hydrodynamics.
- [Release 0.13.2](https://github.com/OpenSourceAWE/KiteModels.jl/releases/tag/v0.13.2) appeared 2026-10-29. Recheck at K0 before comparing tether behaviour. Keep this tool out of the paragliding build.

---

## 4. Wing / glider databases

- [GliderList](https://github.com/Tymolc/GliderList/commit/537b6ec3a2) showed default-branch activity dated 2023-05-30. Historical schema example only. No import planned.
- No comprehensive open paraglider spec database was found. Spec data lives in manufacturer sheets/manuals and EN/LTF test reports.
- **Opportunity**: publish the project's wing database (JSON schema from general-design §4.4) as an open dataset, inviting pilot and manufacturer contributions.

---

## 5. Wind over terrain

### WindNinja — github.com/firelab/windninja
- Diagnostic wind model from the US Forest Service Missoula Fire Sciences Lab, for high-resolution wind in complex terrain.
- Inputs: DEM + vegetation type. Two solvers: mass conservation, and mass + momentum. GUI, CLI and API; Linux and Windows. Can be initialized from mesoscale weather model output.
- [WindNinja 4.0.0](https://github.com/firelab/windninja/releases/tag/4.0.0), published 2026-08-31. Test the exported mesh in P0 before expanding in P3.

### OpenFOAM
- [OpenFOAM Foundation 14](https://openfoam.org/release/14/), published 2026-07-14. Optional offline comparison for selected sites in P6.

---

## 6. Existing simulators (for reference)

Gameplay examples recorded 2026-12-18. Maintenance status unverified. No code reuse proposed.

| Project | Open source | Notes |
|---|---|---|
| FlightGear | Yes | Simulates thermals and ridge lift; thermals are simple cylinders that don't lean downwind. Not paraglider focused. |
| Flight Club (turbo87) | Yes | Browser glider simulator with educational thermal and ridge-lift content. |
| XCSoar | Yes | Glide computer for glider and paraglider pilots, not a simulator; useful for polar formats, task logic and instrument UX. |
| Paragliding Sim (Evan Burrows, itch.io) | No licence stated | Ridge lift, lee-side rotor, thermals — useful as a gameplay benchmark. |
| Glider Sim (5DRealities) | No | Set in Sun Valley, Idaho. |

---

## 7. Other tools

- [Cesium for Unreal 2.32.0](https://github.com/CesiumGS/cesium-unreal/releases/tag/v2.32.0), 2026-12-01. Optional terrain streaming.
- [AeroSandbox 4.2.10](https://pypi.org/project/aerosandbox/4.2.10/), 2026-07-05. Evaluate airfoil estimates against measurements.
- [JSBSim 1.3.3](https://github.com/JSBSim-Team/jsbsim/releases/tag/v1.3.3), 2026-10-16. Architectural reference for rigid aircraft only.
