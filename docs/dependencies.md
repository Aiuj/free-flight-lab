# Dependency Register (P0-A2)

> Single source of truth for approved, conditional, and rejected P0 dependencies, applying [general-design.md §3.4](design/general-design.md#34-dated-software-references) and [p0-prove-the-inputs.md §4 (A2)](implementation/paragliding/p0-prove-the-inputs.md).

| Field | Value |
|---|---|
| Register version | 0.2 (P0–P3) |
| Review date | 2026-12-21 |
| Upstream reference check | 2026-12-18 ([general-design.md §3.4](design/general-design.md#34-dated-software-references)) |
| Workstation | Windows 11 Pro, AMD Ryzen 9 9950X, 32 GB RAM, NVIDIA RTX 5080 (driver `32.0.16.2147`), Meta Quest 3 |
| Owner approval (X6) | **Approved (2026-12-19)** — see [§6 X6 Licence Review Checklist](#6-x6-licence-review-checklist-owner-approval) |

---

## 1. Adoption Rules (§3.4)

1. No third-party C++ library, Python package, Unreal plugin, external executable, or dataset may be added to the repository without an entry in this register.
2. Exclude archived or unsupported projects (e.g. `glidersim`, archived 2025-05-16).
3. Any release **older than 12 months** at the review date requires documented maintenance evidence and an explicit comparison with alternatives before acceptance. Recent commits alone do not establish support.
4. Pin exact versions and checksums (SHA-256 for installers/archives, `uv.lock` for Python packages, CMake pin/hash for C++ libraries) along with a reproduction/verification command.
5. Status values:
   - **Accepted (pending X6)**: Technically vetted for P0; awaits owner licence sign-off (X6).
   - **Conditional (pending X0 / X6)**: Technically vetted; requires toolchain install (X0) or runtime verification before final pin.
   - **Rejected**: Explicitly excluded from P0 (and/or the entire project).

---

## 2. Toolchain, Engine, and External Executables

| Component | Version / Target | Source | Release Date | Licence | Local Status (2026-12-19) | Status |
|---|---|---|---|---|---|---|
| **Visual Studio 2026 / MSVC / Windows SDK** | VS 2026 (18.x), MSVC `14.50` / `14.52`, Windows SDK `10.0.22621.0` | Microsoft (`winget` `Microsoft.VisualStudio.Community`) | 2025–2026 (per UE 5.8.4 `Windows_SDK.json`) | Visual Studio Community EULA (X6 approved 2026-12-19) | **Installed & verified (X0)** | Accepted |
| **CMake** | Bundled with VS 2026 (`VC.CMake.Project`, `>= 3.28`) | Visual Studio Installer | Bundled with VS 2026 | BSD-3-Clause | **Installed & verified (X0)** | Accepted |
| **Ninja** | Bundled with VS 2026 (`VC.CMake.Project`) | Visual Studio Installer | Bundled with VS 2026 | Apache-2.0 | **Installed & verified (X0)** | Accepted |
| **clang-format** | Bundled with VS 2026 (`VC.Llvm.Clang`, LLVM 18–20) | Visual Studio Installer | Bundled with VS 2026 | Apache-2.0 with LLVM Exception | **Installed & verified (X0)** | Accepted |
| **Unreal Engine** | `5.8.4` (Changelist `58902052`, `++UE5+Release-5.8`) | Epic Games Launcher (`C:\Program Files\Epic Games\UE_5.8`) | 2026-06-23 (5.8) / 2026 (5.8.4) | Unreal Engine EULA (X6 approved 2026-12-19) | **Installed** | Accepted |
| **UE 5.8 Built-in Plugins** | `OpenXR`, `XRBase`, `ControlRig`, `IKRig`, `Fab`, `PythonScriptPlugin`, `EditorScriptingUtilities` | Bundled with UE 5.8.4 / Meta Horizon Link | Bundled with UE 5.8.4 | Unreal Engine EULA / Khronos OpenXR Apache-2.0 | **Installed** | Accepted |
| **Download of sites (P4-B17)** | Unreal module `HTTP`, `zlib` 1.3 for the archives, Windows `bcrypt` for SHA-256 | The first two bundled with UE 5.8.4, the last with Windows | Bundled with UE 5.8.4 | Unreal Engine EULA / zlib licence | **Installed** | Proposed, not a new download. The owner reviews it with [ADR-0036](decisions/0036-site-packs.md) |
| **WindNinja** | `4.0.0` (Windows CLI `WindNinja_cli.exe`) | [GitHub `firelab/windninja` v4.0.0](https://github.com/firelab/windninja/releases/tag/4.0.0) | 2026-08-31 | MIT / USFS Public Domain (verify `LICENSE` file in installer/repo — **X6 check**) | Installed, verified `C:\WindNinja\WindNinja-4.0.0\bin\WindNinja_cli.exe` | Accepted (X6 approved 2026-12-19, X7 checksum recorded) |
| **Inno Setup** | `6.7.3` (compiler `ISCC.exe`, per-user install) | [GitHub `jrsoftware/issrc` is-6_7_3](https://github.com/jrsoftware/issrc/releases/tag/is-6_7_3), `winget` `JRSoftware.InnoSetup` | 2026-05-26 | Inno Setup License (free for any use; its setup code ships inside our installer) | Installed 2026-12-28 at the owner's request | Accepted |
| **Git & Git LFS** | Git `2.52.0.windows.1`, Git LFS `3.7.1` | Git for Windows | 2025–2026 | GPL-2.0 (Git, tool only) / MIT (Git LFS) | **Installed** | Accepted |

### Notes on Toolchain & External Tools
- **Banned MSVC builds** (from UE 5.8.4 `Engine\Config\Windows\Windows_SDK.json`): `14.50.0–14.50.35722` (internal compiler errors), `14.44.0–14.44.35210`, `14.40–14.43`, `14.39`. Only MSVC `14.50.35723+` is permitted.
- **WindNinja 4.0.0 checksum (X7, recorded 2026-12-19)**: The original download was no longer on the machine, so the release asset was downloaded again from the approved source into `D:\windsim\data\installers\`.
  - Release asset: `firelab-WindNinja-4.0.0-win64.zip` (186,385,795 bytes), SHA-256 `EF08CEB9C95430674A6F047FE2AC4F6CB06E160A3DFC9499644873056B58ED48`. Matches the `sha256` digest GitHub publishes for the asset (asset last updated 2026-09-08).
  - Installer filename (only file in the zip): `WindNinja-4.0.0-win64.exe` (186,434,064 bytes)
  - Installer SHA-256: `FE15709BEE647892C41A9043A17A6D86A009F18C993DF3CBB5CAEF79C0A3FE8A`
  - Installer Authenticode: *Valid*, signer `CN=Forest Service, O=Forest Service, C=US`, certificate thumbprint `9E75CA73C4E53F9ABEFC66ABB847CEAFA02C785B`, DigiCert timestamp.
  - Installed CLI `C:\WindNinja\WindNinja-4.0.0\bin\WindNinja_cli.exe`: SHA-256 `3B168E9B2E57E830D295D76E87AC548018BF7E20F45A22C8AF76A31B5A68A79F`, Authenticode *Valid* with the same thumbprint.
  - Link between installer and installation: the installed binaries carry the same Forest Service signing certificate as the installer, and WindNinja was installed after the asset was last updated. File-level comparison was not done, because extracting the NSIS payload needs 7-Zip, which is not installed.
  - Reproduce: `Get-FileHash D:\windsim\data\installers\WindNinja-4.0.0-win64.exe -Algorithm SHA256` and `Get-AuthenticodeSignature <file>`. GitHub digest: `gh api repos/firelab/windninja/releases/tags/4.0.0 --jq '.assets[].digest'`.
- **Inno Setup 6.7.3 checksum (P4-B6, 2026-12-28)**: installer `innosetup-6.7.3.exe` SHA-256 `9C73C3BAE7ED48D44112A0F48E66742C00090BDB5BEF71D9D3C056C66E97B732` (verified by `winget`). Installed `ISCC.exe` SHA-256 `0A8757031B33777E4C9CBFFEE40F11A5062B36D25CBE144C1DB73B6102B80AD7`. Licence: `license.txt` in the installed folder.
- **Meta XR Plugin**: **Not adopted in P0.** P0 uses only the built-in UE 5.8 OpenXR plugin.

---

## 3. C++ Libraries (`libwindsim` & `apps/windsim-cli`)

| Library | Version / Target | Source | Release Date | Licence | Maintenance Check | Pin / Checksum | Status |
|---|---|---|---|---|---|---|---|
| **Eigen** | `5.0.1` | [GitLab `libeigen/eigen` 5.0.1](https://gitlab.com/libeigen/eigen/-/releases/5.0.1) | **2025-11-11** (> 12 months old on 2026-12-19) | MPL-2.0 (with `EIGEN_MPL2_ONLY` defined to exclude any LGPL modules) | **Required (> 12 mo):** see §3.1 below | SHA-256 pinned in `cmake/` upon FetchContent adoption (post-X0) | Conditional (pending X0 compiler/UE check & X6) |
| **Catch2** | `3.x` (latest stable 3.7+ / 3.8+) | [GitHub `catchorg/Catch2`](https://github.com/catchorg/Catch2/releases) | Active 2025–2026 | BSL-1.0 (Boost Software License 1.0) | Active releases & CI; standard C++14/20 test framework | Pinned via CMake `FetchContent` hash post-X0; P0 bootstrap tests also build zero-dependency CTest binaries | Accepted (pending X0 & X6) |
| **GoogleTest** | `1.15+` | [GitHub `google/googletest`](https://github.com/google/googletest) | Active 2025–2026 | BSD-3-Clause | Active | — | **Rejected for P0** (Catch2 selected as single C++ test framework to avoid dual frameworks) |
| **nlohmann/json** | `3.11.3` / `3.12.0` | [GitHub `nlohmann/json`](https://github.com/nlohmann/json/releases) | 2025–2026 | MIT | Widely deployed, active maintenance, header-only | Pinned via CMake `FetchContent` hash post-X0 (or vendored single header) | Accepted (pending X0 & X6) |
| **pybind11** | `3.1.0` | [GitHub `pybind/pybind11` v3.1.0](https://github.com/pybind/pybind11/releases/tag/v3.1.0) | 2026-08-06 | BSD-3-Clause | Active; supports Python 3.13 | Pinned via CMake / `uv` for optional task P0-B10 | Accepted for optional B10 (pending X0 & X6) |

### 3.1 Mandatory Maintenance Check: Eigen 5.0.1 (> 12 Months Old)

- **Age**: Eigen `5.0.1` was released on **2025-11-11**, which is **13 months old** as of 2026-12-19 (exceeding the §3.4 12-month threshold).
- **Maintenance evidence**:
  - Upstream GitLab (`gitlab.com/libeigen/eigen`) shows continuous active commits on the default branch through **2026-12-18** (e.g. commit `ac7b60a9` recorded in `general-design.md §3.4`), active issue triage, and CI coverage for modern MSVC/Clang/GCC.
  - Eigen follows a long release cadence between major/minor tags while maintaining stability on stable branches.
- **Alternatives compared**:
  1. **Self-contained core math types (`Vec2`, `Vec3`, `Quat`, `Mat3`)**: Used in `libwindsim/core` for P0 so P0 builds cleanly with zero external C++ dependencies and deterministic strict-FP semantics. Sufficient for P0 rigid 6-DOF, but insufficient for P1+ lifting-line / linear system solves (12–24 canopy sections, matrix inversions, spline fits).
  2. **GLM (OpenGL Mathematics)**: MIT licence, good for 3D graphics vectors/quaternions, but lacks general dense/sparse linear algebra solvers (`NxN` systems, SVD/QR) needed for P1 lifting-line aerodynamics.
  3. **Blaze / Armadillo**: Heavier BLAS/LAPACK runtime dependencies on Windows/MSVC; harder to link cleanly into a static library consumed by Unreal Engine 5.8.
- **Decision**: Keep `libwindsim/core` math types self-contained in P0; **conditionally accept Eigen 5.0.1** (with `EIGEN_MPL2_ONLY` defined) for P1 linear algebra, subject to:
  1. Verifying clean compilation under MSVC 14.50 `/W4 /WX /fp:precise` and UE 5.8 static library linking once X0 is installed.
  2. Checking whether a newer `5.0.x` or `5.1.x` tag is released before P1 begins.
  3. Owner X6 approval of MPL-2.0.

---

## 4. Python Toolchain & Packages (`tools/`, managed by `uv` only)

All Python packages are resolved and locked exclusively via `pyproject.toml` and `uv.lock` (AGENTS.md §4). Never use system `python` or `pip`.

| Package | Version / Target | Source | Release Date | Licence | Purpose | Status |
|---|---|---|---|---|---|---|
| **uv** | `0.11.19` (currently under `%LOCALAPPDATA%\hermes\bin\uv.exe`; reinstall standalone via `astral-sh.uv` per `local-setup.md §2.3`) | Astral (`winget` `astral-sh.uv`) | 2026-06-03 | Apache-2.0 / MIT | Sole Python & venv manager | Accepted (standalone reinstall recommended) |
| **Python** | `3.13` (`3.13.10` installed via `uv`, pinned in `.python-version`) | Python Software Foundation via `uv` | 2025–2026 (3.13 series) | PSF-2.0 | Runtime for `tools/` | Accepted |
| **NumPy** | `>= 2.0` (pinned in `uv.lock`) | PyPI (`numpy`) | Active 2026 | BSD-3-Clause | Arrays, geometry, 6-DOF prototype, wind grids | Accepted (pending X6) |
| **pyproj** | `>= 3.7` (pinned in `uv.lock`) | PyPI (`pyproj`) | Active 2026 | MIT | WGS84 / EPSG:2154 ↔ local Transverse Mercator transforms | Accepted (pending X6) |
| **Matplotlib** | `>= 3.9` (pinned in `uv.lock`) | PyPI (`matplotlib`) | Active 2026 | PSF-based (Matplotlib Licence) | Hillshade, track, altitude, and transect plots | Accepted (pending X6) |
| **Rasterio & GDAL** | Rasterio `1.5.2` (2026-09-30), GDAL `3.13.4` (2026-12-11) — pinned in `uv.lock` when E1/E2 DEM ingestion runs | PyPI (`rasterio`) | 2026-09-30 / 2026-12-11 | BSD-3-Clause (Rasterio) / MIT (GDAL) | Reading IGN RGE ALTI GeoTIFF/ASC tiles and writing WindNinja DEMs | Conditional (verify loaded GDAL runtime version on georeferenced fixture per §3.4 & A5; pending X6) |
| **PyVista (or VTK)** | PyVista `>= 0.44` / VTK `>= 9.3` (pinned in `uv.lock` when F2 runs) | PyPI (`pyvista`, `vtk`) | Active 2026 | MIT (PyVista) / BSD-3-Clause (VTK) | Inspecting WindNinja 4.0.0 VTK mesh output in P0-F2 | Conditional (required for F2; pending X6) |
| **pytest** | `>= 8.3` (dev, pinned in `uv.lock`) | PyPI (`pytest`) | Active 2026 | MIT | Python test suite | Accepted (pending X6) |
| **ruff** | `>= 0.8` (dev, pinned in `uv.lock`) | PyPI (`ruff`) | Active 2026 | MIT | Python linter and formatter | Accepted (pending X6) |

---

## 5. Geospatial & Site Data Sources

| Dataset | Scope in P0 | Source | Licence | Redistribution / Commit Rule | Status |
|---|---|---|---|---|---|
| **IGN RGE ALTI 1 m** | 6 × 6 km around La Romanière (Bouches-du-Rhône, Lambert-93 EPSG:2154, NGF-IGN69 EPSG:5720) | IGN Géoservices (`geoservices.ign.fr`) | **Licence Ouverte / Open Licence v2.0 (Etalab)** — free reuse including commercial, mandatory attribution (`IGN — RGE ALTI 1 m`, edition & date) | Raw downloads stay in `%WINDSIM_DATA%` with SHA-256 manifest. Derived `sites/romaniere-barres-rouges/` stays **git-ignored** until X6 confirms attribution & commit policy | Conditional (pending X6) |
| **FFVL Site Data** | Reference coordinates & elevations for Launch `1875` (43.7021, 4.9854, 251 m) and Landing `1876` (43.6958, 4.9867, 109 m); records `432` and `1159` excluded | [FFVL Intranet](https://intranet.ffvl.fr/terrain/1875) (updated 2026-11-30) | **Unverified / Proprietary terms** — no explicit open redistribution licence confirmed | Do **not** scrape or redistribute bulk FFVL database. Keep minimal reference coordinates only with source citation pending X6 review | Conditional (pending X6) |
| **Annecy launch and landing positions** | Planfait (FFVL 1175), Perroix (FFVL 1157), Forclaz, Semnoz, Entrevernes, Doussard, Lathuile: position, height and orientation only | FFVL values of the design (§5.1); [2012 pilot map](https://www.xcmag.com/wp-content/uploads/2012/02/Paragliding-Map-Of-Annecy-2012.pdf) for the others. Orientations cross-checked on 2026-12-26 with [Barbules](https://barbules.fr/index.php/Site:Annecy) and [Bauges Parapente](https://www.bauges-parapente.com/parapente-semnoz/), positions with the IGN photo | Facts cited from public pages, no database copied | Reference coordinates only, with source. A local pilot must confirm them | Conditional, as for FFVL site data |
| **Syride Site Page** | Secondary elevation reading for Barres Rouges (`260 m`) | [Syride Barres Rouges](https://www.syride.com/fr/sites/Romani%C3%A8re_Barres_Rouges) | Proprietary website (reference citation only) | Never scrape or redistribute; cited solely to document the 9 m launch elevation discrepancy for E3 | Reference only |
| **IGN BD ORTHO® 20 cm (RGB)** | Proposed for P1 site visuals: colour texture over the same 5.2 × 5.2 km site area (Lambert-93 EPSG:2154) | IGN Géoplateforme WMS-R `https://data.geopf.fr/wms-r/wms`, layer `ORTHOIMAGERY.ORTHOPHOTOS` (BD ORTHO, latest national mosaic; `ORTHOIMAGERY.ORTHOPHOTOS.BDORTHO` is the 50 cm version). Metadata record `IGNF_BD-ORTHO` (checked 2026-12-19). Image dates per department: `https://data.geopf.fr/annexes/ressources/fiches/photographies-aeriennes-RVB/geoportail_dates_des_prises_de_vues_aeriennes-RVB.pdf` | **Licence Ouverte / Open Licence v2.0 (Etalab)**, stated in the IGN metadata record. Free reuse, including commercial use, with attribution `IGN — BD ORTHO®, <image year>` | Raw downloads stay in `%WINDSIM_DATA%\ign_bd_ortho\` with a SHA-256 manifest, as for RGE ALTI. Derived textures and Unreal assets stay **git-ignored** and are regenerated locally, unless the owner decides otherwise in §6.1 | Accepted (owner §6.1, 2026-12-19) |
| **Poly Haven 2K Photogrammetry Terrain PBR Surfaces** | P1–P3 close-up & triplanar cliff PBR detail layers (`cliff_side`, `aerial_grass_rock`, `dry_ground_rocks`, `forest_floor`; 2K PNG `Diffuse`, `nor_dx`, `Rough`) | [Poly Haven](https://polyhaven.com/textures) (`dl.polyhaven.org/file/ph-assets/Textures/png/2k/`) | **CC0 1.0 Universal (Public Domain)** — free reuse including commercial, no attribution required | Raw PNG downloads stay in `%WINDSIM_DATA%\polyhaven_terrain\` with `manifest.sha256.json`. Imported Unreal `.uasset` textures in `unreal/WindSimUE/Content/Assets/Terrain/` stay **git-ignored** and are re-imported locally by `generate_site_level.py` | Accepted (owner-approved 2026-12-22) |
| **IGN LiDAR HD (MNT and MNH, 0.5 m)** | Site terrain and measured vegetation heights over the same 6 × 6 km as RGE ALTI (Lambert-93 EPSG:2154, NGF-IGN69 EPSG:5720) | IGN Géoplateforme WMS-R `https://data.geopf.fr/wms-r/wms`, layers `IGNF_LIDAR-HD_MNT_ELEVATION.ELEVATIONGRIDCOVERAGE.LAMB93` (ground) and `IGNF_LIDAR-HD_MNH_ELEVATION.ELEVATIONGRIDCOVERAGE.LAMB93` (height above ground) | **Licence Ouverte / Open Licence v2.0 (Etalab)**, attribution `IGN — LiDAR HD` | Raw downloads stay in `%WINDSIM_DATA%\ign_lidar_hd\` with SHA-256 in `tools/site_pipeline/romaniere_lidar_sources.json`. Derived site data stays **git-ignored**, as for RGE ALTI | Accepted (owner-approved 2026-12-22) |
| **MetaHuman Creator** | Pilot bodies, generated offline by `scripts/unreal.ps1 generate-pilot`, and optional full MetaHuman at `/Game/Assets/Pilot/` | `MetaHumanCharacter` plugin bundled with UE 5.8.4 | Unreal Engine EULA / MetaHuman terms | Created and kept locally. Pilot assets stay **git-ignored**. Cloud rigging and texture download need the owner's Epic sign-in | Accepted (owner-approved 2026-12-22) |
| **IGN data around Lake Annecy (P4)** | Same LiDAR HD, BD ORTHO and RGE ALTI products as above, for `annecy-planfait`: 5.2 km square at full detail (0.5 m and 20 cm), 20.8 km square at 2 m (LiDAR HD) and 1 m (photo), and a 100 × 80 km horizon at 50 m (`ELEVATION.ELEVATIONGRIDCOVERAGE`) and 25 m (photo) | IGN Géoplateforme WMS-R `https://data.geopf.fr/wms-r/wms` | **Licence Ouverte / Open Licence v2.0 (Etalab)** | Raw downloads stay in `%WINDSIM_DATA%`, with SHA-256 in `tools/site_pipeline/annecy-planfait_{lidar,ortho,far}_sources.json`. Derived data stays **git-ignored** | Site requested by the owner 2026-12-24, licence as approved above |
| **IGN data around Moustiers and Aiguines (P4)** | The same IGN products, resolutions and layers as Annecy, BD Forêt V2 and BD TOPO included, for `moustiers-verdon` and `aiguines-verdon` (each a 5.2 km square at full detail, 20.8 km around it, and a horizon) | IGN Géoplateforme WMS-R and WFS, as above | **Licence Ouverte / Open Licence v2.0 (Etalab)** | As for Annecy. SHA-256 in `tools/site_pipeline/{moustiers,aiguines}-verdon_{lidar,ortho,far}_sources.json` | Sites and IGN data requested by the owner 2026-12-24 |
| **IGN data around Saint-André-les-Alpes, Saint-Vincent-les-Forts and Dormillouse (P4)** | The same IGN products, resolutions and layers as Annecy and the Verdon, BD Forêt V2 and BD TOPO included, for `saint-andre-chalvet`, `saint-vincent-les-forts` and `dormillouse-montclar` (each a 5.2 km square at full detail, 20.8 km around it, and a horizon) | IGN Géoplateforme WMS-R and WFS, as above | **Licence Ouverte / Open Licence v2.0 (Etalab)** | As for Annecy. SHA-256 in `tools/site_pipeline/{saint-andre-chalvet,saint-vincent-les-forts,dormillouse-montclar}_{lidar,ortho,far}_sources.json` | Sites and IGN data requested by the owner 2027-01-01 |
| **Saint-André-les-Alpes, Saint-Vincent-les-Forts and Dormillouse positions** | Chalvet Sud-Ouest, Chalvet Ouest (FFVL 5072), Chalvet Est, Les Iscles, Moriez, Saint-Vincent-les-Forts (FFVL 1361), La Tyre, Montclar Plateau de la Chau, Sommet de Dormillouse, Col Saint-Jean: position, height and orientation only | FFVL records 5072 and 1361, [Free-flight guide of the Alpes-de-Haute-Provence](https://www.moustiers.fr/wp-content/uploads/2025/06/vol-libre-04-fr.pdf), public site pages (Aérogliss, Les Ailes du Lac, Montclar, Syride reference only — never scraped), cross-checked against IGN LiDAR HD slopes | Facts cited from public pages, no database copied | Reference coordinates only, with source. A local pilot must confirm them | Conditional, as for FFVL site data |
| **IGN data for the start map (P4)** | The same RGE ALTI and BD ORTHO layers as the horizons, at low resolution, for one 400 × 400 km square over the south-east of France (Lambert-93 E 700 to 1100 km, N 6190 to 6590 km): height at 200 m and photo at 50 m | IGN Géoplateforme WMS-R `https://data.geopf.fr/wms-r/wms` | **Licence Ouverte / Open Licence v2.0 (Etalab)**, attribution `IGN — RGE ALTI, BD ORTHO` | Raw downloads stay in `%WINDSIM_DATA%\ign_region\south-france\`, with SHA-256 in `tools/site_pipeline/region_sources.json`. Derived data and assets stay **git-ignored** | 3D map requested by the owner 2026-12-24, licence as approved above |
| **Verdon launch and landing positions** | Montdenier, Courchon, Reine Jeanne, Vincel, Le Puits, Les Vernis, Galetas: position, height and orientation only | [Free-flight guide of the Alpes-de-Haute-Provence](https://www.moustiers.fr/wp-content/uploads/2025/06/vol-libre-04-fr.pdf), FFVL records 1206, 1208, 1638, 13699 and 5179, [Aiguines site page](http://thermo1223.free.fr/sitesdevol_aiguines.htm?page=sitesdevol_aiguines), OpenStreetMap (nodes 914750745 and 7115544485, © contributors, ODbL) as a cross-check | Facts cited from public pages, no database copied | Reference coordinates only, with source. A local pilot must confirm them | Conditional, as for FFVL site data |
| **IGN BD Forêt® V2** | Forest type (broadleaf, conifer, mixed) that decides the tree species of `annecy-planfait` | IGN Géoplateforme WFS `https://data.geopf.fr/wfs/ows`, type `LANDCOVER.FORESTINVENTORY.V2:formation_vegetale` ([data.gouv.fr](https://www.data.gouv.fr/datasets/bd-foret-version-2)) | **Licence Ouverte / Open Licence v2.0 (Etalab)**, attribution `IGN — BD Forêt® V2` | As above | Used for the owner's request to match the vegetation to the location (2026-12-24). **Owner confirmation pending**, since §6.1 deferred land cover sources |
| **IGN BD TOPO®** | Outline of Lake Annecy (`BDTOPO_V3:plan_d_eau`), and building footprints (`BDTOPO_V3:batiment`) so that roofs are not taken for trees. In the Verdon also three single features: the river in the gorge (`surface_hydrographique`), the Pont du Galetas (`construction_lineaire`) and the campsite outline (`zone_d_activite_ou_d_interet`) | IGN Géoplateforme WFS `https://data.geopf.fr/wfs/ows` | **Licence Ouverte / Open Licence v2.0 (Etalab)**, attribution `IGN — BD TOPO®` | As above | Same as BD Forêt |

The IGN approvals above cover the La Romanière area. Each further site ([adding a site](setup/adding-a-site.md)) needs its area approved and listed here before download. Its checksums go in `tools/site_pipeline/<id>_{lidar,ortho}_sources.json`.

**Flight track sources (P3T):** none is approved yet. The rules are proposed in [ADR-0021](decisions/0021-flight-track-sources-and-aggregation.md). The candidates and their terms are listed in the [P3T plan](implementation/paragliding/p3t-thermals-and-routes.md#where-the-tracks-can-come-from). Add each source here, with its licence, before using it.

### Explicitly Excluded Historical References
- **`glidersim 2022.07.0a`** (`github.com/pfheatwole/glidersim`, released 2022-07-10, **archived 2025-05-16**): **Rejected** per `general-design.md §3.4`. Must not be imported, vendored, or used in implementation, calibration, CI, or runtime.
- **Private IGC tracks & pilot records**: Never a repository dependency; stored strictly in `%WINDSIM_PRIVATE%` under written pilot consent (AGENTS.md §7).

---

## 6. X6 Licence Review Checklist (Owner Approval)

Before committing derived terrain data (`sites/romaniere-barres-rouges/`), adopting C++ libraries via FetchContent, or installing WindNinja 4.0.0, the owner reviews and signs off each item below:

- [x] **Visual Studio 2026 Edition**: Confirm whether **Community** licence terms apply to the owner's organization, or if **Professional** is required (`local-setup.md §2.1`).
- [x] **Unreal Engine 5.8.4 EULA**: Confirm acceptance of Epic Games EULA terms for this project.
- [x] **Eigen 5.0.1 (MPL-2.0)**: Approve conditional adoption with `EIGEN_MPL2_ONLY` enabled and post-X0 MSVC/UE check.
- [x] **C++ Libraries**: Approve **Catch2** (BSL-1.0), **nlohmann/json** (MIT), and optional **pybind11 3.1.0** (BSD-3-Clause).
- [x] **Python Stack**: Approve `uv` (Apache-2.0/MIT), Python 3.13 (PSF-2.0), NumPy (BSD-3-Clause), pyproj (MIT), Matplotlib (PSF), Rasterio/GDAL (BSD-3-Clause/MIT), PyVista/VTK (MIT/BSD-3-Clause), pytest (MIT), ruff (MIT).
- [x] **WindNinja 4.0.0**: Confirm USFS/MIT licence terms for the installed version and record installer SHA-256.
- [x] **IGN RGE ALTI 1 m (Licence Ouverte v2.0)**: Confirm attribution string and decide whether derived heightmaps stay local-regenerated (default) or may be committed.
- [x] **FFVL Site Data**: Confirm permitted use of reference coordinates for launch `1875` / landing `1876` and policy for future sites before any external release.

**Owner sign-off:**
- Reviewer: Owner
- Date: 2026-12-19
- Decision / notes: Approved all X6 licences; derived IGN RGE ALTI terrain stays local-regenerated (git-ignored, not committed).

### 6.1 Site Visuals Approval (Owner, for P1 terrain rendering)

Proposed 2026-12-19 for rendering La Romanière in Unreal. Tick each item you approve, or write your decision next to it.

- [x] **IGN BD ORTHO® 20 cm (Licence Ouverte v2.0)**: approve the source and licence in §5. Attribution `IGN — BD ORTHO®, <image year>` is shown in the app credits.
- [x] **Download**: approve downloading the site area (about 5.2 × 5.2 km, plus a margin) from the Géoplateforme WMS-R into `%WINDSIM_DATA%\ign_bd_ortho\`, with SHA-256 checksums. At 20 cm this is about 26,000 × 26,000 px (about 2 GB uncompressed). The pipeline may also store 50 cm and 1 m versions for distant views.
- [x] **Commit policy**: textures and Unreal Landscape assets derived from RGE ALTI and BD ORTHO stay **git-ignored and regenerated locally** by script (recommended; same rule as X6). Alternative: allow committing them through Git LFS. **Chosen: local, regenerated, not committed.**
- [x] **Unreal approach**: build the terrain as an Unreal **Landscape** generated headless from the same heightmap used by `libwindsim` (recommended). Cesium for Unreal stays an optional later experiment, not adopted.
- [ ] **Not yet approved, decide later**: land cover (ESA WorldCover, Corine Land Cover, OpenStreetMap) for trees and buildings. **Deferred** (left unticked on purpose).

**Owner sign-off:**
- Reviewer: Owner (approved in a Claude Code session; recorded by Claude)
- Date: 2026-12-19
- Decision / notes: Approved all items as recommended: BD ORTHO 20 cm source, licence and download; derived textures and Unreal Landscape assets stay git-ignored and regenerated locally; Unreal Landscape generated from the `libwindsim` heightmap, Cesium not adopted. Land cover deferred.

---

## 7. Verification Commands

Run in PowerShell (non-administrator) to verify installed versions and runtime invariants:

```powershell
# 1. Unreal Engine 5.8.4
Get-Content "C:\Program Files\Epic Games\UE_5.8\Engine\Build\Build.version"

# 2. Git and Git LFS
git --version; git lfs version

# 3. OpenXR Active Runtime
(Get-ItemProperty "HKLM:\SOFTWARE\Khronos\OpenXR\1").ActiveRuntime

# 4. uv and Python 3.13
(Get-Command uv).Source
uv --version
uv python list --only-installed

# 5. Python packages (inside repo after uv sync)
uv run python -c "import numpy, matplotlib, pyproj; print('numpy', numpy.__version__, 'matplotlib', matplotlib.__version__, 'pyproj', pyproj.__version__)"
uv run ruff --version
uv run pytest --version

# 6. Rasterio / GDAL runtime check (once rasterio is added for E1/E2)
# uv run python -c "import rasterio; print('rasterio', rasterio.__version__, 'gdal', rasterio.__gdal_version__)"

# 7. Visual Studio 2026 / MSVC / CMake / Ninja / clang-format (after X0)
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($vs) {
    Get-ChildItem "$vs\VC\Tools\MSVC" -Directory | Select-Object -ExpandProperty Name
    Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\Include" -Directory | Select-Object -ExpandProperty Name
}

# 8. WindNinja 4.0.0 (after X7)
. .\scripts\env.ps1
& $env:WINDSIM_WINDNINJA_CLI --version
```
