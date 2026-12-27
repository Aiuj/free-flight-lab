# ADR-0005: P0 Dependency Selection (Pending X6 Owner Sign-Off)

| Field | Value |
|---|---|
| Status | Proposed — Pending Owner X6 Licence Sign-Off |
| Date | 2026-12-19 |
| Task | P0-A2 |
| References | [dependencies.md](../dependencies.md), [general-design.md §3.4](../design/general-design.md#34-dated-software-references), [local-setup.md](../setup/local-setup.md) |

---

## Context

Stage P0 requires a reproducible Windows C++20 + Unreal Engine 5.8 + Python 3.13 (`uv`) + aerology toolchain. Design §3.4 mandates vetting every candidate's version, release date, archive status, licence, and maintenance evidence (explicitly for any release over 12 months old), and obtaining owner approval (X6) on licences before committing derived data or adopting third-party packages.

## Decision

The full register, verification commands, and X6 licence review checklist live in [docs/dependencies.md](../dependencies.md). Summary of P0 selections:

1. **C++ Toolchain (blocked on X0 install)**:
   - **Visual Studio 2026** (Community or Professional per X6) with **MSVC 14.50 (`>= 14.50.35723`)**, **Windows SDK `10.0.22621.0`**, and bundled **CMake**, **Ninja**, and **clang-format** (avoiding UE 5.8.4's banned MSVC builds).
2. **Unreal Engine & VR**:
   - **Unreal Engine 5.8.4** (installed) + built-in **OpenXR** plugin + **Meta Horizon Link** OpenXR runtime.
   - **Meta XR plugin**: Not adopted in P0.
3. **C++ Libraries**:
   - **Eigen 5.0.1** (MPL-2.0 with `EIGEN_MPL2_ONLY`): Release `5.0.1` (2025-11-11) is > 12 months old. Maintenance check passed based on active GitLab commits through 2026-12-18 (`ac7b60a9`) and comparison against alternatives (GLM lacks linear solvers; Blaze/Armadillo add BLAS/LAPACK burden). **Conditionally accepted** for P1 linear algebra pending post-X0 MSVC/UE static-lib check; P0 core math remains self-contained.
   - **Catch2 v3** (BSL-1.0): Accepted as the single C++ test framework (**GoogleTest rejected** to avoid dual frameworks). Zero-dependency CTest binaries are permitted during P0 bootstrap.
   - **nlohmann/json** (MIT): Accepted for JSON parsing in C++ once FetchContent pinning is verified post-X0.
   - **pybind11 3.1.0** (BSD-3-Clause): Accepted for optional task P0-B10, built against the `uv` Python 3.13 environment.
4. **Python Stack (`uv`-managed only)**:
   - **uv** (standalone reinstall recommended per `local-setup.md §2.3`), **Python 3.13**, **NumPy**, **pyproj**, **Matplotlib**, **pytest**, **ruff**: Accepted pending X6.
   - **Rasterio 1.5.2 / GDAL 3.13.4** and **PyVista / VTK**: Conditionally accepted for E1/E2 and F2 respectively; Rasterio's loaded GDAL runtime version must be verified on a georeferenced fixture per §3.4.
5. **Aerology & Geospatial Data**:
   - **WindNinja 4.0.0** (2026-08-31): Accepted for P0-F pending X6 licence confirmation and X7 installer SHA-256 verification.
   - **IGN RGE ALTI 1 m** (Licence Ouverte v2.0): Raw downloads stay in `%WINDSIM_DATA%`; derived `sites/romaniere-barres-rouges/` stays git-ignored until X6 decides commit policy.
   - **FFVL site data** (records `1875`, `1876`; excluding `432`, `1159`): Minimal reference coordinates only until X6 confirms redistribution terms.
6. **Explicitly Rejected**:
   - **`glidersim 2022.07.0a`** (archived 2025-05-16): Excluded from all code, tests, calibration, and runtime.

## Consequences

- **Positive**: Every P0 tool and library has a documented licence, source, version constraint, and verification command before adoption.
- **Action required**: Owner must complete the **X6 Licence Review Checklist** in [docs/dependencies.md §6](../dependencies.md#6-x6-licence-review-checklist-owner-approval), install **X0** (VS 2026 + long paths), create **X5** data folders, and install **X7** (WindNinja 4.0.0).
