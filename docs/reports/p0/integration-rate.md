# P0-D7 Report: Integration Rate & Integrator Study

| Field | Value |
|---|---|
| Date | 2026-12-19 |
| Task | P0-D7 ([p0-prove-the-inputs.md](../../implementation/paragliding/p0-prove-the-inputs.md) §8) |
| Decision | [ADR-0001: Simulation Rate and Integrator](../../decisions/0001-simulation-rate-and-integrator.md) |
| Hardware | AMD Ryzen 9 9950X (16 cores, single-thread run), 32 GB RAM, Windows 11 Pro |
| Build | `win-release` (`msvc-1952-fp_precise`, Visual Studio 18 Community / MSVC `14.52.37025`, `/O2 /W4 /WX /fp:precise /fp:except-`) |
| Wind & Terrain | Synthetic 4 km × 4 km ridge heightmap (`.r16`, 20 m cell) + `SyntheticRidgeWind` (6 m/s from South, **synthetic**) |
| Model status | P0 rigid 6-DOF generic EN-B (`generic-en-b-p0`, all performance figures **estimate**) |

---

## 1. Reproduction Command

Run on an otherwise idle workstation (no concurrent C++ or Unreal builds):

```powershell
.\scripts\build.ps1 -Preset win-release
.\build\win-release\libwindsim\tests\windsim_bench_rate_study.exe
```

Source: [bench_rate_study.cpp](../../../libwindsim/tests/bench_rate_study.cpp).

---

## 2. Accuracy Results vs Reference (RK4 @ 10,000 Hz)

All scenarios use identical timed controls mapped to ticks with `FixedClock::tick_for_time` (`k * dt >= t`), sampled on a common 10 Hz comparison grid.

| Scenario | Candidate | Max Pos Diff (m) | Final Pos Diff (m) | Max Hdg Diff (deg) | Mean Sink Diff (m/s) | TD Time Diff (s) | TD Tick Diff |
|---|---|---:|---:|---:|---:|---:|---:|
| `trim_glide_120s` | `rk4_500hz` | 0.000083 | 0.000083 | 0.00002 | 0.000009 | n/a | n/a |
| `trim_glide_120s` | `rk4_1000hz` | 0.000063 | 0.000063 | 0.00001 | 0.000005 | n/a | n/a |
| `trim_glide_120s` | `euler_1000hz` | 0.013240 | 0.002678 | 0.00001 | 0.000002 | n/a | n/a |
| `mirrored_turns_20s` | `rk4_500hz` | 0.033450 | 0.033450 | 0.02753 | 0.000119 | n/a | n/a |
| `mirrored_turns_20s` | `rk4_1000hz` | 0.015844 | 0.015844 | 0.01300 | 0.000059 | n/a | n/a |
| `mirrored_turns_20s` | `euler_1000hz` | 0.026931 | 0.025249 | 0.03832 | 0.000077 | n/a | n/a |
| `brake_sequence_30s` | `rk4_500hz` | 0.011346 | 0.011207 | 0.02265 | 0.000041 | n/a | n/a |
| `brake_sequence_30s` | `rk4_1000hz` | 0.005350 | 0.005271 | 0.01070 | 0.000019 | n/a | n/a |
| `brake_sequence_30s` | `euler_1000hz` | 0.021334 | 0.016211 | 0.03360 | 0.000291 | n/a | n/a |
| `touchdown_glide` | `rk4_500hz` | 0.000460 | 0.000460 | 0.00033 | 0.000030 | 0.000000 | 0.00 |
| `touchdown_glide` | `rk4_1000hz` | 0.001718 | 0.001718 | 0.00017 | 0.000014 | 0.000000 | 0.00 |
| `touchdown_glide` | `euler_1000hz` | 0.026410 | 0.019976 | 0.00178 | 0.000015 | 0.000000 | 0.00 |

---

## 3. Single-Thread Step Cost (120,000 steps)

Measured after 5,000 warmup steps, including `HeightmapTerrain` and `SyntheticRidgeWind` sampling on every step.

| Candidate | Steps | Mean (µs) | p50 (µs) | p99 (µs) | Budget (µs) | p99 % Budget | Flag (>20%) |
|---|---:|---:|---:|---:|---:|---:|---|
| `rk4_500hz` | 120,000 | 1.681 | 1.600 | 1.900 | 2,000.0 | 0.095% | OK |
| `rk4_1000hz` | 120,000 | 1.679 | 1.600 | 1.800 | 1,000.0 | 0.180% | OK |
| `euler_1000hz` | 120,000 | 0.498 | 0.500 | 0.600 | 1,000.0 | 0.060% | OK |

---

## 4. Conclusion

- **Selected default**: **RK4 @ 1,000 Hz** (ADR-0001).
- All candidates meet every pre-stated accuracy threshold and stay well below the 20% p99 tick-budget threshold on the Ryzen 9 9950X.
- Peak line loads and ground-contact stability are **not measurable in P0** and will be added when P1/P2 introduces multi-body coupling, line elasticity, and ground contact.
