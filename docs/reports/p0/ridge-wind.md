# P0-F1–F4 Ridge Wind Experiment Report (WindNinja 4.0.0)

| Field | Value |
|---|---|
| Site | La Romanière – Barres Rouges (`sites/romaniere-barres-rouges`, IGN RGE ALTI 1 m → 20 m UTM31N DEM) |
| Date | 2026-12-19 |
| Hardware | AMD Ryzen 9 9950X (16 cores), 32 GB RAM, Windows 11 Pro |
| Solver | WindNinja 4.0.0 CLI (`momentum_flag = true`, 300 iterations, `mesh_resolution = 50 m`, `num_threads = 8`) |
| Provisional directions | `180.0°`, `202.5°`, and midpoint `191.25°` @ `6.0 m/s` (10 m AGL, neutral stability) — *pilot direction confirmation pending `X1`* |
| Reproduction command | `uv run python -m tools.windninja.experiment_f4` |
| Overall F4 verdict | **PASS** (importer works on real WindNinja 4.0.0 momentum solves; positive windward lift verified) |

---

## 1. F2 — VTK Output Inspection (Before Importer)

Inspected `romaniere_20m_180_6_50m.vtk` with PyVista (`0.49.3`) / VTK before implementing `tools/windninja/import_vtk.py`:

- **Mesh type**: `vtkStructuredGrid` (mass-solver mesh sampled from momentum solution, as documented by WindNinja 4.0.0 CLI).
- **Dimensions**: `104 × 104 × 20` (`216,320` points, `201,571` cells).
- **Horizontal coordinates**: Exact DEM CRS (`EPSG:32631` UTM Zone 31N, metres), bounds `x ∈ [657398.46, 662548.46]`, `y ∈ [4838126.98, 4843276.98]` (inset 25 m from the 5.2 × 5.2 km DEM edges).
- **Vertical coordinate**: Absolute orthometric elevation `z` in metres MSL (`NGF-IGN69`), spanning `0.0 .. 321.5 m AGL` at Launch 1875 (domain top `569.7 m MSL`).
- **Vector array**: `point_data['wind_vectors']` shape `(N, 3)` = `(u_east, v_north, w_up)` in **m/s** (verified by setting `output_speed_units = mps`). Range of `w`: `[-0.972, +2.401] m/s`.
- **Second-format cross-check (`*_vel.asc` @ 20 m AGL)**: median `6.37 m/s`, max `10.01 m/s`, consistent with the VTK `k=9` (~21.3 m AGL) layer.
- **Inspection plot**: `build/demo/windninja_vtk_inspection.png`.

---

## 2. F1 & F3 — Solves, Importer Agreement & Cost Scaling

| Case | From (°) | Wall Time (s) | VTK Size (MB) | `.wsgrid` Size (MB) | Direct VTK vs `.wsgrid` `w` RMSE (m/s) | Max `|w|` Diff (m/s) |
|---|---:|---:|---:|---:|---:|---:|
| `romaniere-wn4-180deg-6ms` | 180.00 | 43.22 | 9.90 | 1.08 | 0.0203 | 0.1228 |
| `romaniere-wn4-202p5deg-6ms` | 202.50 | 42.50 | 9.90 | 1.08 | 0.0193 | 0.1068 |
| `romaniere-wn4-191p25deg-6ms` | 191.25 | 43.78 | 9.90 | 1.08 | 0.0186 | 0.1143 |

### Cost Scaling (AMD Ryzen 9 9950X, 8 threads/solve)
- **Mean solve wall time**: `43.17 s` (`0.096` CPU-hours/solve)
- **128 solves** (16 directions × 8 speeds/stabilities): `~1.53 h` wall time, `~137.8 MiB` uncompressed `.wsgrid`
- **288 solves** (16 directions × 18 speeds/stabilities): `~3.45 h` wall time, `~310.1 MiB` uncompressed `.wsgrid`
- **Python `WsGrid.sample_agl` latency** (10,000 random queries): p50 `12.70 µs`, p99 `22.20 µs` (C++ `GriddedWind` is sub-microsecond; see ADR-0001).
- **Known limitation (§5.6)**: Horizontal trilinear interpolation along terrain-following AGL layers mixes different absolute elevations on steep slopes; measured via direct VTK vs `.wsgrid` checks above (`w` RMSE ≤ `0.0203 m/s`).

---

## 3. F4 — Pre-Stated Interpolation Thresholds & Transect Results

### Pre-Stated Thresholds (from P0 §6.4)
- **Sign agreement of `w` where `|w| > 0.3 m/s`**: `≥ 95.0%`
- **RMSE of `w` (50/50 blend of 180° & 202.5° vs held-out 191.25° solve)**: `≤ 0.30 m/s`

### Measured Results Across 3 Transects (`x = -200, 0, +200 m`, `y ∈ [-700, +500] m`, `20 / 50 / 100 m AGL`)
- **RMSE of `w` (50/50 blend vs midpoint)**: **`0.0196 m/s`** (threshold `≤ 0.30 m/s` → **PASS**)
- **Max `|error|` of `w`**: **`0.0396 m/s`**
- **Sign agreement where `|w| > 0.3 m/s`** (`n = 1089` points): **`100.00%`** (threshold `≥ 95.0%` → **PASS**)
- **Windward positive lift check (`w > 0` on south-facing slope at 20 m AGL)**: **PASS**
  - Transect `x = -200 m`: max windward `w = +1.449 m/s`
  - Transect `x = 0 m` (Launch 1875): max windward `w = +1.344 m/s`
  - Transect `x = +200 m`: max windward `w = +1.048 m/s`
- **Transect plot**: `build/demo/windninja_f4_transects.png`.
