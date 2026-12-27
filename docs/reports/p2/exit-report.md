# P2 Readiness & Exit Report — Launch and PCVR at La Romanière

> **Status: Open after owner report of VR discomfort and insufficient forward progress.**
> Per [AGENTS.md §6](../../../AGENTS.md#6-unreal-engine-58) and [general-design.md §9 P2](../../design/general-design.md#p2--launch-and-pcvr-at-la-romanière-68-weeks), AI agents cannot wear the Quest 3 headset, judge flight handling or VR comfort, or confirm RTX 4070/5070 target GPU performance. All human, headset, pilot, and target-GPU items remain strictly **`pending evidence`** until completed in [owner-validation-checklist.md](owner-validation-checklist.md) and signed off by the owner.

| Field | Value |
|---|---|
| Stage | P2 — Launch and PCVR at La Romanière |
| Date | 2026-12-20 |
| Simulation branch / commit | `p2/sim-launch` (`23c0618`, verified PASS by independent reviewer) |
| Unreal / VR branch / commit | `p2/ue-vr` (`4561b7c`, merges `23c0618`) |
| Docs / QA branch | `p2/docs-qa` |
| Hardware (workstation) | AMD Ryzen 9 9950X, 32 GB RAM, **NVIDIA RTX 5080**, Windows 11 Pro, UE 5.8.4 |
| Decision records | [ADR-0009](../../decisions/0009-p2-launch-inflation-and-capi-v03.md), [ADR-0010](../../decisions/0010-p2-vr-comfort-input-and-tracking-loss.md), [ADR-0011](../../decisions/0011-p2-training-wind-fields-and-capi-v04.md) |
| Supporting reports | [wind-investigation.md](wind-investigation.md), [owner-validation-checklist.md](owner-validation-checklist.md) |

---

## Review fixes, 2026-12-20

Build `9c306a2` on `p0/P2-D4-ridge-harness` supersedes the builds below. Claude reviewed the Codex P2-D4 work and fixed what it found.

**Eye placement.** In `03779b7` the eye offset rotated with the glider. In a 45° bank the eye moved about 1.2 m sideways around the simulated point while the horizon stayed level. The offset now stays in world up, so rolling into a turn no longer moves the head through space. The eye is 165 cm above the feet on the ground and 125 cm in flight, blending between 1 m and 5 m AGL. Both heights are estimates. Comfort in the headset is not verified.

**Training winds.** The soaring field is now generic (`synthetic_soaring`), with every La Romanière value in `scenarios/romaniere-p2-soaring.json`. The C API is v0.4.0 for the new wind type ([ADR-0011](../../decisions/0011-p2-training-wind-fields-and-capi-v04.md)). Unreal reads the practice and soaring winds from their scenarios instead of repeating them. The reference flight is unchanged: +17.5 m at 20 s, +2.17 m/s vertical wind and +0.83 m/s climb at 50 s 184 m west of launch, 283.804 m MSL (+32.6 m) at 60 s. Replay matched 60/60 checkpoints.

**Guidance.** The desktop HUD shows the next action during pre-launch, inflation, the launch run and after landing. The VR deck shows the Touch controller equivalent in the same place as the key hints.

**Verification on the workstation above (RTX 5080):**

- `./scripts/ci.ps1` from clean preset folders passed: 38 Python tests and 7/6/6 CTest cases. CTest now flies both training scenarios and checks replay and reset.
- `./scripts/build.ps1 -Preset win-dev` (the library the editor links), then `./scripts/unreal.ps1 build`, `test` and `package` passed. All 15 Unreal tests passed, including the eye-offset checks and a live switch to soaring that reproduces the scenario's state hash.
- `./scripts/unreal.ps1 profile -QualityProfile FlatScreen -ProfileFrames 300` logged C API v0.4.0 and `romaniere-p2-soaring.json` in the packaged build.

```powershell
$cli = './build/win-release/apps/windsim-cli/windsim-cli.exe'
$scenario = 'scenarios/romaniere-p2-soaring.json'
& $cli run --scenario $scenario --out-csv build/soaring.csv --out-recording build/soaring.jsonl
& $cli replay --scenario $scenario --recording build/soaring.jsonl
```

**Still open.** Headset comfort, the eye-height blend, line clearance and the new prompts need the [checklist](owner-validation-checklist.md). The wing laid out behind the pilot does not follow the slope. Before the eye fix it was partly below the terrain; it now floats about 0.75 m above it at mid-span. Fitting it to the terrain is a follow-up.

## Soaring and harness update, 2026-12-20

*Superseded by `9c306a2` above.* Build `03779b7` supersedes the practice default below. The packaged desktop log confirmed `romaniere-p2-soaring.json` in a 300-frame offscreen run on the RTX 5080. Local CI passed (38 Python, 7/6/6 CTest), as did all 15 Unreal tests. The Quest 3 still needs a [seated and standing clearance check](owner-validation-checklist.md).

The new training field uses a 3.30–3.80 m/s breeze, a 120 m terrain slope estimate with lift fading above the slope, and a cycling thermal west of launch that shifts downwind with height. These parameters are synthetic estimates. They do not establish P3 site accuracy.

The reference flight gained 17.5 m above takeoff by 20 s. Seven seconds of right brake (0.55) and right weight shift (0.4) turned it west. At 50 s the local vertical wind was +2.17 m/s and the glider was climbing at +0.83 m/s. At 60 s it was 32.6 m above launch. The CLI script drives the reference turn. The game leaves steering to the pilot.

```powershell
$cli = './build/win-release/apps/windsim-cli/windsim-cli.exe'
$scenario = 'scenarios/romaniere-p2-soaring.json'
& $cli run --scenario $scenario --out-csv build/soaring.csv --out-recording build/soaring.jsonl
& $cli replay --scenario $scenario --recording build/soaring.jsonl
```

All 60 checkpoints matched. The harness shares stabilization with the camera and hands. Recenter waits for a valid headset pose. The geometry test covers both bank directions and an offset eye position. It cannot assess headset comfort.

## Owner feedback and retest, 2026-12-20

The packaged `-vr` log at 15:00 UTC recorded C API v0.2.0 and `romaniere-p1-ridge.json`. This was a P1 flight. At frame 5, OpenXR reported `XR_ERROR_CALL_ORDER_INVALID` acquiring a swapchain image. Check for recurrence and dropped frames on the new build before drawing conclusions about cause.

Build `2b21eb9` starts with a practice flight on heading 171.5°. Its uniform 3.5 m/s headwind and constant +0.43 m/s lift are deliberate training aids. The WindNinja case and wing coefficients are unchanged. Use W before launch to select the original ridge scenario. In flight W changes wind immediately and R restarts on the selected bearing. The airborne comparison retains both 6 m/s cases.

Reproduce on the workstation above with `./build/win-release/apps/windsim-cli/windsim-cli.exe run --scenario scenarios/romaniere-p2-practice.json --out-csv build/practice.csv`. The 6 s inflation/run script with 10% trim brakes and no speed bar reached 4.08 m/s groundspeed and 23.52 m AGL at 30 s. Touchdown at 170.2 s was 104.21 m east and 697.28 m south of launch, close to the FFVL 1876 point (~105 m east, 700 m south). This checks reachability only. Field boundaries and pilot handling remain unverified.

Both VR profiles cancel simulated roll and pitch for camera and hands while preserving heading and real head movement. Dual grips no longer brake during launch. The 13 Unreal tests include `WindSim.P2.PracticeApproach` and composed camera rotation checks. After clean preset rebuilds, `./scripts/ci.ps1` passed (38 Python tests and 7/6/6 CTest cases). The Unreal build, test and package commands below passed. `./scripts/unreal.ps1 profile -QualityProfile FlatScreen -ProfileFrames 300` confirmed C API v0.3.0 and `romaniere-p2-practice.json` in the packaged log. Headless editor startup logged an OpenXR 1.1 request against a 1.0 loader. Verify the live Link runtime separately. The following tables retain the original P2 baseline.

## 1. Exit Criteria Status

| Criterion ([p2-launch-and-pcvr.md §1.4](../../implementation/paragliding/p2-launch-and-pcvr.md#14-exit-criteria-from-general-designmd-9-p2--p1-exit-report)) | Status | Evidence & Limits |
|---|---|---|
| **1. Wind & flight instrumentation + CLI alignment** | **Pass** *(automated)* | Root cause of P1 spawn bug fixed in `windsim_capi.cpp` (`v_ground = v_air + local_wind(pos, 0)`), restoring exact Galilean invariance across headings (`Va0 = 10.56 m/s`, uniform `z25 = 254.68 m`, `hdgF = hdg0`). P1 legacy comparison (`289.342 m` vs `254.554 m`, `+34.788 m`) preserved in `test_p1_capi.cpp`. `headwind_ms` / `crosswind_ms` added to `ws_telemetry_t`. `apps/windsim-cli` aligned with nested C API scenarios (`288.674 m` vs `254.676 m`, `+33.998 m`). Full findings in [wind-investigation.md](wind-investigation.md). |
| **2. Desktop launch-to-landing loop** | **Pass** *(automated)* · **Pending evidence** *(human desktop flight)* | Barres Rouges Launch 1875 (`251.16 m`, `19.8°`) and Landing 1876 (`109.76 m`, `5.1°`) verified via `world.terrain`. Deterministic `ground_ready -> inflating -> ground_handling -> airborne -> landed -> reset` state machine, abort, brake release, and turn recovery (`roll < 0.10 rad`, `yaw rate < 0.02 rad/s` at 15 s) pass CTest and UE `WindSim.P2.LaunchToLandingLoop` (`t = 278.80 s`, `MSL = 104.8 m`, `AGL = 0.00 m`, exact hash reset). Human desktop feel & visual foot contact await [owner-validation-checklist.md §2](owner-validation-checklist.md#2-desktop-launch-to-landing-checklist). |
| **3. Quest 3 PCVR integration** | **Pass** *(automated)* · **Pending evidence** *(in-headset)* | Free-look isolation, controller tracking-loss guard (`0.25 s` grace, `0.65 / s` safe hold ramp, `0.35 s` recovery blend, high-contrast HUD banner), recentering (`View` / `LocalFloor`), virtual toggle pull (`55 cm`) + progressive haptics, stick weight shift + optional calibrated lean, comfort toggles (vignette, stabilized horizon, seated mode), quality profiles (`VrComfort72Hz`, `VrQuality90Hz`, `FlatScreen` with no Lumen / no RT), and canopy/line ground-to-air visuals pass 12/12 headless UE automation tests (`p2/ue-vr` @ `4561b7c`). Live Quest 3 Link headset tracking, haptics, and comfort await [owner-validation-checklist.md §3](owner-validation-checklist.md#3-quest-3-pcvr-controls-safety--comfort-checklist). |
| **4. Architecture boundary & determinism** | **Pass** | Dependency-rule check PASS; `win-release-core` (sport-free) 6/6 PASS; `WindSimUE` links strictly via `windsim.h` v0.3.0; fixed 1,000 Hz ticks (`/fp:precise`); reset, replay, debug-flag, and overlay/canopy-state replay-hash invariance pass CTest and UE `WindSim.P2.*`. |
| **5. Pilot validation (2–3 pilots) & 72/90 Hz profiling** | **Pending evidence** | Offscreen desktop RTX 5080 CSV baseline recorded below. Live Quest 3 **72 Hz** and **90 Hz** profiling (CPU/GPU p99, missed frames, reprojection/ASW) on RTX 5080, **RTX 4070/5070 target-class GPU** sign-off, and feedback from **2–3 pilots** remain open in [owner-validation-checklist.md](owner-validation-checklist.md). |

---

## 2. Automated Verification Summary

### 2.1 Simulation & CLI (`p2/sim-launch` @ `23c0618`)

- `./scripts/ci.ps1`: **PASS** (independently verified by `verifier` agent)
  - Dependency-rule check: PASS
  - Python (`uv run ruff check`, `ruff format --check`, `pytest`): 38/38 PASS
  - C++ `clang-format`: 43/43 files clean
  - CTest: `win-debug` 7/7 PASS, `win-release` 6/6 PASS, `win-release-core` (sport-free) 6/6 PASS

### 2.2 Unreal Engine Host & Package (`p2/ue-vr` @ `4561b7c`)

- `./scripts/unreal.ps1 build` (Win64 Development, UE 5.8.4): **PASS**
- `./scripts/unreal.ps1 test` (`WindSim` suite): **12/12 PASS**:
  - `WindSim.P0.SmokeTest`
  - `WindSim.P1.DriftPointHostAdapter`
  - `WindSim.P1.OverlayReplayHashInvariance`
  - `WindSim.P1.RidgeVsUniformHeightGain` (`+21.77 m`)
  - `WindSim.P1.TerrainAndVegetationLoad`
  - `WindSim.P1.VrControllerInputMapping`
  - `WindSim.P2.CanopyStatesAndReplayHashInvariance`
  - `WindSim.P2.LaunchToLandingLoop` (Barres Rouges ground launch → liftoff → valley touchdown `t = 278.80 s, MSL = 104.8 m, AGL = 0.00 m` → exact reset hash)
  - `WindSim.P2.VrFreeLookIsolation`
  - `WindSim.P2.VrRecenterAndComfortProfiles`
  - `WindSim.P2.VrTrackingLossFallback`
  - `WindSim.P2.VrVirtualToggleAndHaptics`
- `./scripts/unreal.ps1 package` (Win64 Development → `build/packages/Windows/WindSimUE.exe`): **PASS** (`ExitCode = 0`, `2m 09s`).

---

## 3. Performance Measurements & Target-GPU Status

### 3.1 Desktop Offscreen Sample — **RTX 5080** (compatibility only, NOT VR)

Measured on `p2/ue-vr` (`4561b7c`), **NVIDIA RTX 5080**, AMD Ryzen 9 9950X, Windows 11 Pro, UE 5.8.4 Development, D3D12, `1600×900` offscreen, no headset/sound, Barres Rouges P2 ground-launch start (`1,500` frames after `300`-frame warmup):

| Metric (ms) | Median | p95 | p99 |
|---|---:|---:|---:|
| Frame | `1.615` | `1.987` | `2.200` |
| Game thread | `0.718` | `0.837` | `0.913` |
| Render thread | `1.611` | `1.983` | `2.188` |
| GPU | `0.742` | `0.780` | `1.030` |

> **Caveat:** This offscreen desktop capture excludes stereo rendering, OpenXR/Link compositing, and headset presentation. It establishes **no** VR 72/90 Hz or RTX 4070/5070 performance guarantee.

### 3.2 Quest 3 72 Hz / 90 Hz & Target-Class GPU Status

| Profile | Hardware | Budget | Result |
|---|---|---|---|
| **VR comfort (72 Hz)** | RTX 5080 + Quest 3 Link | `13.89 ms` | **`pending evidence`** (fill via [owner-validation-checklist.md §4.2](owner-validation-checklist.md#42-timing--reprojection-table--workstation-rtx-5080-compatibility-only)) |
| **VR quality (90 Hz)** | RTX 5080 + Quest 3 Link | `11.11 ms` | **`pending evidence`** (keep 90 Hz open if only 72 Hz passes) |
| **VR comfort (72 Hz) & VR quality (90 Hz)** | **RTX 4070 / 5070** (design §8 target) | `13.89 / 11.11 ms` | **`pending evidence`** (not yet tested on target-class GPU) |

---

## 4. Reproduction Commands

```powershell
# 1. Full C++ & Python local CI
./scripts/ci.ps1

# 2. Unreal Editor build, headless automation tests (12/12), Win64 package & desktop CSV profile
./scripts/unreal.ps1 build
./scripts/unreal.ps1 test
./scripts/unreal.ps1 package
./scripts/unreal.ps1 profile -QualityProfile FlatScreen -ProfileFrames 1800

# 3. Owner Quest 3 PCVR sessions (72 Hz comfort vs 90 Hz quality)
& .\build\packages\Windows\WindSimUE.exe -vr -WindSimProfile=VrComfort72Hz -log
& .\build\packages\Windows\WindSimUE.exe -vr -WindSimProfile=VrQuality90Hz -log
```

---

## 5. Remaining Human Steps Before P2 Sign-Off

1. **Owner & 2–3 pilot flights (`P2-D4`):** Complete desktop launch-to-landing, Quest 3 safety/comfort checks, and separate 72 Hz / 90 Hz profiling in [owner-validation-checklist.md](owner-validation-checklist.md), then update §1 and §3.2 above.
2. **Handling / physics decision:** Use pilot brake-release, turn-recovery, and perceived-wind feedback to decide whether `generic-en-b-p0` trim calibration or extra physics DOFs (8–9 DOF) are justified before P3.
3. **Target GPU verification:** Keep RTX 4070/5070 target sign-off open until measured on target-class hardware.
4. **Separate P0 evidence:** Continue local pilot launch-patch confirmation (`P0-X1`) and authorized private IGC tracks + consent in `%WINDSIM_PRIVATE%` (`P0-X2`).

## P3 planning

Retain the design estimate of 6–8 weeks for local aerology after P2 sign-off. Re-estimate if pilot feedback requires a new wing model or tracking work. Practice flights cannot substitute for independent weather-matched track days. P2-D3 independent review of the original UE and documentation branches is still open on the board.
