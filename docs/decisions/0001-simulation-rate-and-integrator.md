# ADR-0001: Simulation Rate and Integrator

| Field | Value |
|---|---|
| Status | Proposed (P0-D7 measured evidence; pending owner sign-off) |
| Date | 2026-12-19 |
| Task | P0-D7 ([p0-prove-the-inputs.md](../implementation/paragliding/p0-prove-the-inputs.md) §8) |
| Design reference | [general-design.md](../design/general-design.md) §4.3 |
| Supporting report | [integration-rate.md](../reports/p0/integration-rate.md) |

---

## 1. Context

`libwindsim` advances physics on a dedicated fixed-tick clock (`t = tick × dt`, ADR-0002 / `docs/conventions.md`). Before Phase 1 adds multi-section canopies, apparent mass, and Unreal snapshot interpolation, P0-D7 must choose the baseline fixed simulation rate and integrator from measured accuracy and single-threaded timing data on this workstation.

## 2. Pre-Stated Acceptance Thresholds

Thresholds defined before running the benchmark (against an offline **RK4 @ 10,000 Hz** reference, with identical timed controls mapped via `FixedClock::tick_for_time`):

| Metric | Threshold |
|---|---|
| Max position difference (120 s trim glide) | `<= 0.50 m` |
| Max position difference (20 s mirrored turns / 30 s brake sequence) | `<= 0.25 m` |
| Max heading difference | `<= 0.50 deg` |
| Mean sink difference | `<= 0.005 m/s` |
| Touchdown time difference | `<= 0.010 s` |
| Single-thread p99 step time | `<= 20%` of tick budget (`<= 200 µs` at 1,000 Hz; `<= 400 µs` at 500 Hz) |

## 3. Measured Results

- **Hardware**: AMD Ryzen 9 9950X (16 cores, single-threaded benchmark), 32 GB RAM, Windows 11 Pro. *(Note: Ryzen 9 9950X is faster than many player CPUs; hence the strict 20% p99 budget flag.)*
- **Build**: `win-release` (`msvc-1952-fp_precise`, Visual Studio 18 Community / MSVC `14.52.37025`, `/O2 /W4 /WX /fp:precise /fp:except-`).
- **World**: 201×201 16-bit `.r16` `HeightmapTerrain` (4 km × 4 km synthetic ridge, 20 m cell) + `SyntheticRidgeWind` (6 m/s from South, explicitly labelled *synthetic*), so every step exercises terrain and wind sampling.
- **Reproducing command**:
  ```powershell
  .\scripts\build.ps1 -Preset win-release
  .\build\win-release\libwindsim\tests\windsim_bench_rate_study.exe
  ```

### Accuracy vs Reference (RK4 @ 10,000 Hz)

| Scenario | Candidate | Max Pos Diff (m) | Final Pos Diff (m) | Max Hdg Diff (deg) | Mean Sink Diff (m/s) | TD Time Diff (s) | TD Tick Diff |
|---|---|---:|---:|---:|---:|---:|---:|
| `trim_glide_120s` | `rk4_500hz` | 0.000083 | 0.000083 | 0.00002 | 0.000009 | n/a | n/a |
| `trim_glide_120s` | `rk4_1000hz` | **0.000063** | **0.000063** | **0.00001** | **0.000005** | n/a | n/a |
| `trim_glide_120s` | `euler_1000hz` | 0.013240 | 0.002678 | 0.00001 | 0.000002 | n/a | n/a |
| `mirrored_turns_20s` | `rk4_500hz` | 0.033450 | 0.033450 | 0.02753 | 0.000119 | n/a | n/a |
| `mirrored_turns_20s` | `rk4_1000hz` | **0.015844** | **0.015844** | **0.01300** | **0.000059** | n/a | n/a |
| `mirrored_turns_20s` | `euler_1000hz` | 0.026931 | 0.025249 | 0.03832 | 0.000077 | n/a | n/a |
| `brake_sequence_30s` | `rk4_500hz` | 0.011346 | 0.011207 | 0.02265 | 0.000041 | n/a | n/a |
| `brake_sequence_30s` | `rk4_1000hz` | **0.005350** | **0.005271** | **0.01070** | **0.000019** | n/a | n/a |
| `brake_sequence_30s` | `euler_1000hz` | 0.021334 | 0.016211 | 0.03360 | 0.000291 | n/a | n/a |
| `touchdown_glide` | `rk4_500hz` | 0.000460 | 0.000460 | 0.00033 | 0.000030 | 0.000000 | 0.00 |
| `touchdown_glide` | `rk4_1000hz` | 0.001718 | 0.001718 | **0.00017** | **0.000014** | **0.000000** | **0.00** |
| `touchdown_glide` | `euler_1000hz` | 0.026410 | 0.019976 | 0.00178 | 0.000015 | 0.000000 | 0.00 |

### Single-Thread Step Cost (120,000 steps)

| Candidate | Steps | Mean (µs) | p50 (µs) | p99 (µs) | Tick Budget (µs) | p99 % Budget | Flag (>20%) |
|---|---:|---:|---:|---:|---:|---:|---|
| `rk4_500hz` | 120,000 | 1.681 | 1.600 | 1.900 | 2,000.0 | 0.095% | OK |
| `rk4_1000hz` | 120,000 | 1.679 | 1.600 | **1.800** | 1,000.0 | **0.180%** | **OK** |
| `euler_1000hz` | 120,000 | 0.498 | 0.500 | 0.600 | 1,000.0 | 0.060% | OK |

All three candidates pass every pre-stated accuracy and cost threshold.

## 4. Decision

Adopt **RK4 at 1,000 Hz (`dt = 0.001 s`)** as the default simulation rate and integrator for P0 and the start of P1.

**Rationale**:
1. **Best accuracy across all scenarios**: max position error is `0.016 m` on 20 s turns, `0.005 m` on the 30 s brake/weight-shift/speed-bar sequence, and `0.000063 m` over a 120 s trim glide, with exact touchdown timing (`0.00` ticks diff).
2. **Over 100× timing headroom**: single-thread `p99 = 1.800 µs` is `0.180%` of the 1,000 µs tick budget on the Ryzen 9 9950X, leaving ample margin for P1 canopy sections (12–24 sections), apparent mass, and slower player CPUs.
3. **Clean tick mapping**: 1,000 Hz gives exact 1 ms tick alignment for timed control scripts and 1,000-tick (1.0 s) replay hash checkpoints.
4. Keep `semi_implicit_euler` implemented and selectable in scenarios as a candidate for stiff-line or contact substeps in P1/P2.

## 5. Limitations & Re-Evaluation Rule

- **Not measurable in P0**: Peak line loads and ground-contact stability are *not measurable* in P0 because the P0 rigid 6-DOF model has no line elasticity, pilot–wing joint, or ground contact response (§1.2, §8).
- **Mandatory P1 rerun rule**: Every P1/P2 model increment that adds canopy sections, lifting line, apparent mass, pilot–wing multi-body coupling, line elasticity, or ground contact **must rerun `windsim_bench_rate_study`** and update this decision record if p99 exceeds 20% of the tick budget or accuracy thresholds are violated.
