# ADR-0008: P1 Aerial-Imagery Vegetation Classification & UE Terrain/Foliage Pipeline

| Field | Value |
|---|---|
| Status | Accepted (P1) |
| Date | 2026-12-20 |
| Tasks | P1-A1, P1-A2, P1-A3, P1-C2 |
| References | [p1-first-desktop-flight.md](../implementation/paragliding/p1-first-desktop-flight.md), [dependencies.md §6.1](../dependencies.md#61-site-visuals-approval-owner-for-p1-terrain-rendering), [conventions.md §5](../conventions.md#5-unreal-engine-boundary-p1) |

---

## Context

In [dependencies.md §6.1](../dependencies.md#61-site-visuals-approval-owner-for-p1-terrain-rendering) (owner-approved 2026-12-19), the project approved:
- **IGN RGE ALTI 1 m** (already acquired in P0) and **IGN BD ORTHO® 20 cm** RGB aerial imagery (Licence Ouverte v2.0),
- Building La Romanière in Unreal Engine 5.8 as an **Unreal Landscape** regenerated locally from the same heightmap used by `libwindsim`,
- Keeping derived textures, landcover outputs, and Unreal Landscape assets **git-ignored** and locally regenerated,
- Deferring external third-party land-cover datasets (ESA WorldCover, Corine Land Cover, OpenStreetMap) until a later owner decision.

To make La Romanière visually recognizable and spatially legible during desktop ridge flight (judging height AGL, ridge clearance, and landing approach) without adopting any unapproved datasets or Python dependencies, P1 needs a reproducible terrain, ortho, and Provence vegetation pipeline grounded exclusively in the approved inputs.

## Options Considered

1. **Bare orthophoto drape only (no 3D vegetation)**
   - Fastest to build, but flying 10–30 m above a flat photo gives poor height-AGL and speed cues, and fails to represent the Aleppo pine groves and Mediterranean garrigue around Eyguières.
2. **Adopt external land-cover datasets now (ESA WorldCover / OSM / IGN LiDAR HD)**
   - Higher thematic/canopy-height accuracy, but explicitly **not yet approved** in `dependencies.md §6.1` (and violates AGENTS.md §7 to download unapproved sources).
3. **Aerial-imagery RGB + DEM terrain/vegetation pipeline + UE Landscape & HISM (chosen)**
   - Derive a `4033 × 4033` 16-bit UE Landscape heightmap directly from the existing `.r16` tiles with native UE `ZScale = 100.0` (`0–512 m`, `0.78125 cm/step`) so visual terrain matches `libwindsim::HeightmapTerrain` to sub-centimetre precision.
   - Texture the Landscape with locally acquired IGN BD ORTHO 20 cm RGB imagery (`ortho_overview.png` + `ortho_tiles/`).
   - Classify land cover and generate deterministic seeded vegetation instances directly from **BD ORTHO RGB spectral indices** (`ExG`, `VARI`, `GLI`, local brightness/shadow texture) combined with **RGE ALTI 1 m slope, elevation, and aspect** (excluding steep Barres Rouges limestone cliffs) plus explicit **clear-zone exclusions** around Launch 1875 (`>= 30 m`) and Landing 1876 (`>= 60 m`), using only approved Python packages (`numpy`, `rasterio`, `pyproj`, `matplotlib`).
   - Populate Unreal Engine via `UHierarchicalInstancedStaticMeshComponent` (HISM) with aggressive distance culling/LODs and **no Lumen / no ray tracing**, keeping the scene within a 90 Hz VR-ready budget (`15,000–45,000` instances).

## Decision

Adopt **Option 3** for P1:
- **Terrain parity**: `sites/romaniere-barres-rouges/terrain/ue_landscape_heightmap.png` (`4033 × 4033`, 16-bit PNG, north-to-south, `ZScale = 100.0`, `location_cm = [-260000, -260000, 25600]`, `scale_cm = [128.96825396825398, 128.96825396825398, 100.0]`) + `ue_terrain_meta.json`.
- **Vegetation & landcover**: `sites/romaniere-barres-rouges/landcover/{landcover_classes.png, vegetation_instances.csv, landcover_meta.json}` with 7 classes (`0=open_grass_meadow`, `1=bare_rock_cliff`, `2=road_built_up`, `3=garrigue_scrub`, `4=scattered_trees`, `5=dense_forest`, `6=rock_outcrop`) and mandatory launch/landing clear zones.
- **Collision separation**: Visual HISM foliage in P1 is purely visual; `libwindsim` ground contact continues to query `HeightmapTerrain` deterministically.

## Future Upgrade Path (Optional, Requires Owner Approval in `docs/dependencies.md`)

When scaling to Planfait/Annecy (P4) or refining obstacle fidelity (P2–P4), the same `landcover/` file contract (`landcover_classes.png` + `vegetation_instances.csv`) can be upgraded without changing `WindSimUE` by incorporating any of these open/French datasets once approved:
- **IGN BD ORTHO® IRC (Infrared Colour, Licence Ouverte v2.0)**: Adds Near-Infrared (NIR) band for true NDVI vegetation/rock/shadow separation, dramatically improving conifer vs shadow classification on steep slopes.
- **IGN LiDAR HD (MNS / MNT / classified point cloud, Licence Ouverte v2.0)**: Provides direct Canopy Height Model (`CHM = MNS - MNT`) for exact tree heights, individual crown peaks, and power-line/building obstacle heights.
- **ESA WorldCover 10 m & OpenStreetMap (ODbL)**: Adds building footprints, roads, water bodies (Lake Annecy), and power lines (critical paragliding hazards per design §5.3).

## Consequences

- **Positive**: Zero unapproved data sources or packages; deterministic, reproducible local build; sub-centimetre UE↔`libwindsim` terrain parity; stable `landcover/` contract that seamlessly accepts LiDAR/IRC/OSM upgrades later.
- **Negative**: RGB-only spectral classification can occasionally confuse dark cliff shadows with dense Mediterranean pines; mitigated in P1 by combining RGB indices with RGE ALTI 1 m slope masks and verifying visually via `build/demo/romaniere_ortho_vegetation.png`.
