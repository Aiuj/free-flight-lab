# P2 — Launch and PCVR at La Romanière: Implementation Plan

> Detailed plan for stage P2 of the [general design](../../design/general-design.md#p2--launch-and-pcvr-at-la-romanière-68-weeks) (v0.8), revised from the [P1 exit report](../../reports/p1/exit-report.md#p2-plan). P2 resolves the P1 wind/climb instrumentation findings, aligns CLI and host scenario loading, adds deterministic desktop ground handling, inflation, foot launch and landing at La Romanière–Barres Rouges, and completes Quest 3 PCVR integration with free-look isolation, tracking-loss handling, recentering, controller brakes/haptics, comfort options, quality profiles, and separate 72 Hz / 90 Hz profiling.

| | |
|---|---|
| Version | 1.0 — 2026-12-20 |
| Status | In progress |
| Design reference | general-design.md v0.8: §3.1–3.2, §4.1–4.4, §7.1–7.3, §8, §9 (P2) |
| Dependencies & visuals | [docs/dependencies.md](../../dependencies.md) (no new third-party libraries without owner approval) |
| Conventions | [docs/conventions.md](../../conventions.md) (frozen ENU/FRD/ESU frames, wind, ticks, quantization) |
| Execution | AI coding agents under one human owner ([AGENTS.md](../../../AGENTS.md)) |
| Task board | [p2-status.md](p2-status.md) |

---

## 1. Grounding in P1 and Scope

### 1.1 Verified P1 baseline (`a756271` flight build, closed 2026-12-20)

- **Simulation core (`libwindsim`)**: C++20, `/fp:precise`, 1,000 Hz RK4 ([ADR-0001](../../decisions/0001-simulation-rate-and-integrator.md)), FNV-1a replay hashing ([ADR-0002](../../decisions/0002-recording-format-and-state-hash.md)), `windsim.h` v0.2.0, `test.drift_point` verified in `win-release-core` (sport-free) and `WindSimUE`.
- **La Romanière site & Unreal host (`WindSimUE`, UE 5.8.4)**: `4033×4033` Landscape (`3.75 mm` max vertex error; `8.94 cm` interior RMSE and `1.123 m` max interior difference — requiring explicit foot-contact verification at launch and landing in P2), 16K IGN BD ORTHO mosaic, `100,000` vegetation placements with placeholder trees hidden per owner preference, single-row VR stereo instrument strip, procedural canopy/lines, vario/wind audio, and Win64 Development packaging.
- **Open items carried directly into P2 from [P1 exit report](../../reports/p1/exit-report.md)**:
  1. Owner reported excessive perceived headwind and weak climb during P1 VR flight; scripted C API run showed `+34.788 m` ridge advantage over uniform wind yet only `+4.342 m` absolute climb (and `-0.08 m/s` vario at 25 s). `windsim_capi.cpp` initial airspeed conversion seeded ground velocity without adding local wind.
  2. `apps/windsim-cli` legacy scenario loader did not read the nested P1 scenario format used by `windsim_capi` / `WindSimUE`.
  3. Complete desktop landing/audio/restart checklist, individual brake release & turn recovery checks, independent pilot feedback, and headset 72 Hz / 90 Hz profiling remained `pending evidence`.

### 1.2 Separate P0 carry-overs (tracked, do not block P2 engineering)

- **P0-X1 (local pilot meeting & launch patch confirmation)**: Provisional launch remains FFVL 1875 `(0.0, 0.0, 251.16 m)` until confirmed with a local pilot.
- **P0-X2 (authorized private IGC tracks & consent in `%WINDSIM_PRIVATE%`)**: Automated tests continue to use synthetic site-frame fixtures only.
- **Target GPU sign-off (RTX 4070 / 5070)**: Development workstation has an **RTX 5080**. Per [AGENTS.md §6](../../../AGENTS.md#6-unreal-engine-58) and design §8, RTX 5080 measurements demonstrate compatibility only; RTX 4070/5070 target compliance remains `pending evidence` until tested on target-class hardware.

### 1.3 Out of scope for P2

- Multi-direction wind library interpolation, procedural thermals, volumetric clouds, and turbulence (P3).
- Planfait / Annecy site package and external alpha packaging (P4).
- Unapproved third-party libraries or external land-cover datasets (`docs/dependencies.md`).
- Unnecessary 8–9 DOF or multi-section lifting-line rewrites before pilot brake-release and turn-recovery checks identify a concrete handling gap.

### 1.4 Exit criteria (from general-design.md §9 P2 & P1 exit report)

P2 is complete when every criterion below is recorded in `docs/reports/p2/exit-report.md` as *pass*, *fail*, or *pending evidence* (agents **never** mark human/headset/pilot checks as *pass*):

1. **Wind & flight instrumentation + CLI alignment**: Initial airspeed/ground-velocity seeding bug investigated and resolved, wind projections / airspeed / sink / net climb documented in `docs/reports/p2/wind-investigation.md`, `apps/windsim-cli` aligned with the nested scenario format, and the P1 ridge-vs-uniform comparison preserved as a regression test.
2. **Desktop launch-to-landing loop**: Confirmed Barres Rouges launch/landing terrain contact, deterministic simplified inflation, ground handling, foot launch, ridge passes, landing, and reset/restart (`ground_ready -> inflating -> airborne -> landed -> reset`) exposed via `windsim.h` v0.3.0; brake release and turn recovery verified in automated tests and prepared for pilot evaluation.
3. **Quest 3 PCVR integration**: The same launch-to-landing route runs in Quest 3 PCVR with free-look isolated from steering, controller tracking-loss detection and safe input hold/neutralization with HUD indicator, seated/standing view recentering, controller brakes with haptic feedback, stick weight shift, optional calibrated headset lean, visual canopy/lines reflecting ground and airborne states, comfort options (dynamic vignette, stabilized horizon, seated mode), and explicit quality profiles ("VR comfort" 72 Hz, "VR quality" 90 Hz, "flat screen").
4. **Architecture boundary & determinism**: `core` and `world` never include sport/UE/Python headers; Unreal talks only through `windsim.h`; `win-release-core` builds and passes without paragliding; fixed ticks, `/fp:precise`, and bit-identical replay hashes across resets and HUD/overlay toggles hold in CTest and headless UE automation.
5. **Pilot validation & 72/90 Hz profiling (`A→O`)**: Owner and 2–3 pilot comfort/handling feedback recorded via `docs/reports/p2/owner-validation-checklist.md`; 72 Hz and 90 Hz profiles measured separately (CPU/GPU p99, missed frames, reprojection) on named hardware (RTX 5080), keeping the 90 Hz target open if only the 72 Hz comfort profile passes, and keeping RTX 4070/5070 target sign-off as `pending evidence` until measured on target-class hardware.

---

## 2. Workstreams and Tasks

Provisional calendar estimate from the P1 exit report: **6–8 weeks** (mostly owner headset sessions, hardware access, and pilot scheduling), reviewed after Workstream A.

### Workstream A — Wind & Flight Instrumentation + CLI Alignment (`libwindsim/`, `apps/windsim-cli/`, `tests/`)

| ID | Task | By | Size | Depends on | Done when |
|---|---|---|---|---|---|
| **P2-A1** | **Wind & climb instrumentation investigation** | A | S | P1 baseline | Measured comparison of wind projections along instantaneous heading, cross-ridge drift, airspeed, sink, and net climb across matched tracks and brake settings; root cause of `windsim_capi.cpp` initial airspeed/ground-velocity seeding bug documented. |
| **P2-A2** | **Fix initial airspeed seeding & preserve P1 regression** | A | S | P2-A1 | `windsim_capi.cpp` correctly composes initial ground velocity from airspeed vector + local wind; P1 ridge-vs-uniform height-gain regression preserved and passing in CTest. |
| **P2-A3** | **Align `windsim-cli` scenario loader with C API / host** | A | S | P2-A2 | `apps/windsim-cli` loads the nested scenario format (site manifest, gridded/uniform/synthetic wind, equipment, initial state) so CLI and C API / Unreal produce matching traces on P1 and P2 scenarios. |

### Workstream B — Desktop Launch, Inflation, Ground Handling & Landing (`libwindsim/`, `scenarios/`, `tests/`)

| ID | Task | By | Size | Depends on | Done when |
|---|---|---|---|---|---|
| **P2-B1** | **Launch & landing terrain contact verification** | A | S | P2-A2 | Barres Rouges Launch 1875 and Landing 1876 terrain heights/normals queried through `world` (respecting §3.2 dependency rule); contact offset and slope checks verified against `HeightmapTerrain` and UE Landscape parity notes. |
| **P2-B2** | **Simplified inflation, ground handling & launch/landing state machine** | A | M | P2-B1 | Deterministic `ground_ready -> inflating -> airborne -> landed` transitions and reset in `libwindsim/sports/paragliding`; fixed ticks, `/fp:precise`, no wall clock; brake release and turn recovery dynamics verified. |
| **P2-B3** | **C API v0.3.0 & P2 launch-to-landing scenarios** | A | S | P2-B2 | `windsim.h` v0.3.0 cleanly exposes ground/inflation/launch/landing telemetry and control inputs with backwards-compatible pure-C POD helpers; P2 launch-to-landing scenario(s) committed in `scenarios/`. |
| **P2-B4** | **C++ unit, integration, replay & sport-free tests** | A | S | P2-B3 | CTest verifies launch-to-landing determinism, brake release, turn recovery, replay hash invariance, and `win-release-core` (no paragliding); `scripts/ci.ps1` passes cleanly. |

### Workstream C — Quest 3 PCVR Integration, Comfort & Profiles (`unreal/WindSimUE/`, `scripts/unreal.ps1`)

| ID | Task | By | Size | Depends on | Done when |
|---|---|---|---|---|---|
| **P2-C1** | **Quest 3 VR input, free-look isolation, tracking-loss & recentering** | A | M | P1 baseline | Headset free look never steers the wing; controller tracking loss safely holds/neutralizes inputs without snap and shows a clear HUD indicator; seated/standing view recenter works; controller brakes include virtual toggle travel + haptic feedback; stick weight shift + optional calibrated headset lean wired. |
| **P2-C2** | **Comfort options, quality profiles & canopy/lines ground-to-air visuals** | A | M | P2-C1 | Dynamic vignette, optional stabilized horizon, seated mode toggle, and explicit quality profiles ("VR comfort" 72 Hz, "VR quality" 90 Hz, "flat screen") implemented with no Lumen / no ray tracing; canopy & lines reflect inflation, ground handling, launch, airborne, and landed states. |
| **P2-C3** | **Wire C API v0.3.0 launch-to-landing loop in `WindSimUE`** | A | M | P2-B3, P2-C2 | Desktop and Quest 3 both run `ground_ready -> inflating -> launch -> ridge passes -> landing -> restart` strictly through `windsim.h` v0.3.0. |
| **P2-C4** | **Unreal `WindSim.P2.*` automation tests & Win64 package** | A | S | P2-C3 | Headless automation tests verify launch-to-landing loop, free-look isolation, tracking-loss fallback, recentering, comfort profiles, and overlay/HUD replay-hash invariance; `./scripts/unreal.ps1 build`, `test`, and `package` pass; desktop CSV profile sample captured and labelled with RTX 5080. |

### Workstream D — Documentation, Verification, Pilot Validation & Stage Exit (`docs/`)

| ID | Task | By | Size | Depends on | Done when |
|---|---|---|---|---|---|
| **P2-D1** | **P2 plan, status board, README & owner/pilot validation checklist** | A | S | P1 exit | `p2-launch-and-pcvr.md`, `p2-status.md`, `README.md` P2 row, and `docs/reports/p2/owner-validation-checklist.md` (including 72/90 Hz profiling protocol) committed. |
| **P2-D2** | **Wind investigation report & P2 decision records** | A | S | P2-A2, P2-B3, P2-C2 | `docs/reports/p2/wind-investigation.md` and P2 ADRs (launch/inflation & C API v0.3.0; VR comfort/input/tracking-loss) committed with reproducible commands and measurements. |
| **P2-D3** | **Independent code, build & docs verification** | A | S | P2-B4, P2-C4, P2-D2 | Independent verifier checks dependency rule, determinism, P1 regression preservation, launch/VR features, doc honesty (`pending evidence` for human/headset/target-GPU checks), `scripts/ci.ps1`, and Unreal build/test/package. |
| **P2-D4** | **Owner & 2–3 pilot desktop + Quest 3 validation & 72/90 Hz profiling** | A→O | M | P2-D3 | Owner and 2–3 pilots complete `docs/reports/p2/owner-validation-checklist.md` on desktop and Quest 3; 72 Hz and 90 Hz timings/reprojection logged on RTX 5080 (RTX 4070/5070 target kept open until tested). |
| **P2-D5** | **P2 exit report & P3 re-estimate** | A→O | S | P2-D3 | `docs/reports/p2/exit-report.md` records pass/fail/pending evidence for every §1.4 criterion, build commits, hardware labels, effort, and P3 readiness. |

---

## 3. Technical Rules & Interface Boundaries

- **Dependency rule (AGENTS.md §3, design §3.2)**: `libwindsim/core` and `libwindsim/world` never include sport, Unreal, or Python headers. `WindSimUE` interacts with `libwindsim` exclusively through `libwindsim/capi/include/windsim/capi/windsim.h`.
- **Determinism (AGENTS.md §10)**: Fixed 1,000 Hz ticks (`t = tick × dt`), `/fp:precise`, counter-based RNG only. Visual canopy animation, VR vignette, HUD, and path overlays never feed back into simulation state; replay hashes must remain bit-identical across overlay/HUD toggles and resets.
- **VR rendering constraints (AGENTS.md §6, design §3.1)**: No Lumen and no ray tracing in VR levels. OpenXR runtime only (no unapproved plugins).
- **What an agent cannot verify (AGENTS.md §6)**: Agents prepare packaged builds, automated tests, checklists, and report templates, and **never** mark headset tracking, VR comfort, pilot handling feel, or RTX 4070/5070 target performance as *pass*.
- **Privacy (AGENTS.md §7)**: Never copy private IGC tracks, pilot names, or consent records from `%WINDSIM_PRIVATE%` into the repository or reports. Use anonymized pilot labels (`Pilot A`, `Pilot B`, `Pilot C`) in committed checklists/reports.

---

## 4. Decision Records & Reports Produced by P2

- `docs/decisions/0009-p2-launch-inflation-and-capi-v03.md` — Launch/inflation/ground-handling state machine & C API v0.3.0 contract.
- `docs/decisions/0010-p2-vr-comfort-input-and-tracking-loss.md` — Quest 3 VR input mapping, free-look isolation, tracking-loss safety, comfort options, and 72/90 Hz quality profiles.
- `docs/reports/p2/wind-investigation.md` — Measured P1 wind/climb root-cause investigation and verification of the fix.
- `docs/reports/p2/owner-validation-checklist.md` — Step-by-step owner and 2–3 pilot validation checklist and 72/90 Hz profiling protocol & tables.
- `docs/reports/p2/exit-report.md` — P2 stage readiness / exit report with explicit *pass* / *fail* / *pending evidence* status per exit criterion.
