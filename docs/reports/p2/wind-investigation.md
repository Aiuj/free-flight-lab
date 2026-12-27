# P2 Wind & Climb Investigation — La Romanière

> Investigation triggered by the [P1 exit report](../p1/exit-report.md) after the owner reported excessive perceived headwind and weak climb during P1 VR flight at La Romanière–Barres Rouges.

| Field | Value |
|---|---|
| Stage / Task | P2-A1, P2-A2, P2-D2 |
| Date | 2026-12-20 |
| Baseline build | P1 flight build `a756271` |
| Fix branch / commit | `p2/sim-launch` (`23c0618`) |
| Site & Wind | `sites/romaniere-barres-rouges/` (IGN RGE ALTI 1 m + WindNinja 4.0.0 `180° @ 6 m/s` vs uniform `180° @ 6 m/s`) |
| Equipment | `generic-en-b-p0.json` (`85 kg` pilot harness mass; parameters labelled *estimate* per design §4.4) |

---

## 1. Executive Summary

The investigation identified **three distinct causes** behind the owner's P1 observation ("excessive perceived headwind and difficulty gaining height"):

1. **Initial airspeed-to-ground-velocity seeding bug in `windsim_capi.cpp` (fixed in P2-A2):** `initial_state.airspeed_ms` was converted directly into an ENU ground velocity vector *before* loading the wind provider and without adding `local_wind(pos, 0)`. This injected an artificial initial airspeed spike (`13.76 m/s` at heading `95°`, up to `18.03 m/s` at heading `180°`) and `+18°..+23°` weathercocking yaw transient at spawn.
2. **Unvalidated P0 wing trim speed vs WindNinja ridge speedup (explains perceived headwind; not silently retuned):** The rigid 6-DOF `generic-en-b-p0` estimate settles to `8.09 m/s` (`29.1 km/h`) hands-up and `7.65 m/s` (`27.5 km/h`) at `0.15` brake — slower than its nominal `38 km/h` target — while WindNinja `180° @ 6 m/s` accelerates to `7.46–7.56 m/s` at ridge height. Facing directly into the wind (`hdg = 180°`, `brk = 0.15`) leaves only `0.83 m/s` (`~3 km/h`) forward groundspeed. Per [general-design.md §4.4](../../design/general-design.md) and [AGENTS.md §11](../../../AGENTS.md#11-style), wing parameters were **not** silently retuned without independent polar/pilot evidence; the values remain marked *estimate*.
3. **Narrow net climb margin and heading-dependent ridge drift (explains weak climb):** Air-relative sink (`1.20–1.23 m/s`) nearly balances the ridge updraft (`1.37–1.50 m/s`), leaving a modest net vario of `+0.14..+0.27 m/s`. Flying cross-wind at `hdg = 95°` drifts `+167.5 m` north past the ridge crest in 25 s (`+3.67 m` climb), whereas crabbing into the southerly wind at `hdg = 135°` stays inside the lift band (`+53.1 m` north drift, `avgW = 1.50 m/s`) and climbs `+6.95 m` (`avgVario = +0.27 m/s`).

---

## 2. Root Cause #1: Initial Velocity Seeding Bug & Fix

### Defect (pre-fix `windsim_capi.cpp`)

When loading a scenario with `initial_state.airspeed_ms`, `windsim_capi.cpp` constructed the initial ENU velocity vector purely from `airspeed_ms` and `heading_deg`, treating it as ground velocity without adding the local wind vector `w(pos_0, t=0)`.

- At `hdg = 95°`: initial airspeed jumped to **`13.76 m/s`** (instead of `10.56 m/s`).
- At `hdg = 180°` (facing into the southerly wind): initial airspeed jumped to **`18.03 m/s`**.
- The large initial sideslip/airspeed error triggered an immediate **`+18°..+23°` weathercocking yaw transient** right after spawn.

### Fix (`p2/sim-launch`)

Compute initial ground velocity after loading the wind provider:

$$\mathbf{v}_{\text{ground},0} = \mathbf{v}_{\text{air},0} + \mathbf{w}(\mathbf{p}_0, 0)$$

- Post-fix initial airspeed is **`10.56 m/s`** identically across all headings (`95°`, `135°`, `180°`).
- **Galilean invariance verified in uniform wind (`180° @ 6 m/s`, 25 s):** `z25 = 254.68 m`, `dz = -30.32 m`, and `hdgF = hdg0` identically at `95°`, `135°`, and `180°`.
- **P1 regression preserved:** The legacy P1 velocity-seeding comparison (`289.342 m` ridge vs `254.554 m` uniform, `+34.788 m` ridge advantage) is explicitly preserved as a dedicated regression test so P1 baseline continuity is never lost.

---

## 3. Root Causes #2 & #3: Matched 25 s Wind & Climb Measurements

All runs below: 25 s, 85 kg pilot harness, `generic-en-b-p0` (*estimate*), real La Romanière terrain, WindNinja `180° @ 6 m/s` ridge wind vs uniform `180° @ 6 m/s` wind, starting at `285 m` MSL.

| Case | Wind Mode | Heading (`°`) | Brake | Initial `Va0` (m/s) | Final `z25` (m) | Net `dz` (m) | Ridge Advantage vs Uniform (m) | North Drift `dN` (m) | Notes |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| P1 legacy ref (pre-fix) | Ridge (`180° @ 6 m/s`) | 95 | 0.15 | 13.76 | 289.342 | +4.342 | +34.788 | — | Preserved as P1 regression test (`uniform z25 = 254.554 m`) |
| Post-fix uniform | Uniform (`180° @ 6 m/s`) | 95 / 135 / 180 | 0.15 | 10.56 | 254.68 | -30.32 | 0.00 | — | Exact Galilean invariance (`hdgF = hdg0`) |
| Post-fix cross-ridge | Ridge (`180° @ 6 m/s`) | 95 | 0.15 | 10.56 | 288.67 | +3.67 | +33.99 | +167.5 | Drifts past ridge crest into weaker lift |
| Post-fix crabbed ridge | Ridge (`180° @ 6 m/s`) | 135 | 0.15 | 10.56 | 291.95 | +6.95 | +37.27 | +53.1 | Holds lift band (`avgW = 1.50 m/s`, `avgVario = +0.27 m/s`) |
| Post-fix into-wind | Ridge (`180° @ 6 m/s`) | 180 | 0.15 | 10.56 | — | — | — | — | `avgHW = 7.46 m/s`, `avgVa = 7.65 m/s` → `avgVg = 0.83 m/s` (`~3 km/h`) |

Additional settled trim observations (`generic-en-b-p0`, *estimate*):
- **Hands-up (`brk = 0.0`):** `avgVa = 8.09 m/s` (`29.1 km/h`), air-relative sink `~1.20 m/s`.
- **Light brake (`brk = 0.15`):** `avgVa = 7.65 m/s` (`27.5 km/h`), air-relative sink `1.20–1.23 m/s`.
- **WindNinja ridge speedup:** `7.46–7.56 m/s` horizontal wind at ridge height for a `6 m/s` domain reference speed, with updraft `w = 1.37–1.50 m/s`.

### Interpretation for Pilot Evaluation

- The simulator is physically consistent once the spawn bug is fixed: a wing trimming at `27.5–29.1 km/h` (*estimate*) facing a `27 km/h` ridge-accelerated wind will barely penetrate (`~3 km/h` groundspeed), and `1.37–1.50 m/s` lift minus `1.20–1.23 m/s` sink produces a realistic gentle `+0.14..+0.27 m/s` climb when crabbed into the lift band.
- Whether `generic-en-b-p0`'s trim speed should later be calibrated closer to a typical `36–38 km/h` EN-B polar is deferred to pilot validation (P2-D4 / P3) with explicit versioned calibration rather than ad-hoc tweaking.
- New C API v0.3.0 telemetry fields `headwind_ms` and `crosswind_ms` expose exact wind projections along instantaneous heading so pilots and HUD overlays can distinguish true headwind from cross-ridge drift.

---

## 4. Barres Rouges Launch & Landing Terrain Contact Check (P2-B1)

Queried directly from `libwindsim::HeightmapTerrain` (`sites/romaniere-barres-rouges/`):

| Location | Site ENU `(E, N)` (m) | Terrain Elevation (m MSL) | FFVL Reference | Slope | Wind @ 2 m AGL (ENU, m/s) |
|---|---|---|---|---|---|
| Launch 1875 (origin) | `(0.0, 0.0)` | `251.16 m` | `251 m` | `19.8°` | `(0.12, 6.21, 1.14)` |
| Launch patch 15 m south | `(0.0, -15.0)` | `245.58 m` | — | `7.5°` | — |
| Landing 1876 | `(104.80, -699.97)` | `109.76 m` | `109 m` | `5.1°` | — |

---

## 5. CLI & Host Alignment Verification (P2-A3)

`apps/windsim-cli` (`run` / `replay` / `verify`) now uses the C API nested scenario loader with timed `commands`, `--base-dir`, and enriched telemetry CSV output (`headwind_ms`, `crosswind_ms`, inflation/ground state). On the real La Romanière P1 scenarios, `windsim-cli` matches the C API:
- `scenarios/romaniere-p1-ridge.json`: `z25 = 288.674 m`
- `scenarios/romaniere-p1-uniform.json`: `z25 = 254.676 m` (ridge advantage **`+33.998 m`**)

## 6. Reproduction

Verified on `p2/sim-launch` (`23c0618`), Windows 11 Pro, AMD Ryzen 9 9950X, MSVC 14.50 (`/fp:precise`):

```powershell
./scripts/ci.ps1
. ./scripts/dev-env.ps1
ctest --preset win-release -R windsim.p1.capi -V
ctest --preset win-release-core -V
./build/win-release/apps/windsim-cli/windsim-cli.exe run scenarios/romaniere-p1-ridge.json --base-dir .
./build/win-release/apps/windsim-cli/windsim-cli.exe run scenarios/romaniere-p1-uniform.json --base-dir .
```

All checks in `./scripts/ci.ps1` passed: dependency-rule check, `ruff` + `pytest` (38/38), `clang-format` (43/43), `win-debug`, `win-release` (6/6), and sport-free `win-release-core` (6/6).
