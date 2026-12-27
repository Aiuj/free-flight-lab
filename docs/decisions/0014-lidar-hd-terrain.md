# ADR-0014: Use IGN LiDAR HD for the ground and the plants

| Field | Value |
|---|---|
| Status | Source approved by the owner (2026-12-22). Implementation awaiting review |
| Stage | P3 follow-up |
| Scope | `tools/site_pipeline/{acquire_lidar,resample_site,vegetation}.py`, all data derived from the terrain |

## Context

RGE ALTI, as the IGN service delivers it, holds about 4 m of real detail ([ADR-0013](0013-rge-alti-native-lattice.md)). Rock bands, ledges and gullies were missing. Plant positions and heights were guessed from the colour of the aerial photo.

IGN LiDAR HD covers the site at 0.5 m under Licence Ouverte v2.0, with two products: MNT (bare ground) and MNH (height of plants and buildings above the ground). All 18 tiles have no gaps. Neighbouring MNT pixels differ almost everywhere, so the samples are real and not an enlarged coarser grid.

## Decision

1. The site terrain comes from the MNT, low-pass filtered to the existing 1 m site grid. The site format, the simulation code and the 4033 x 4033 Unreal landscape do not change.
2. Plants come from the MNH. A cell is a plant when nothing is higher within a radius that grows with its height. Position, height and crown width are measured. The species is an *estimate*. Buildings are removed by their smooth roofs or their colour, and anything taller than 30 m is treated as a mast.
3. The 100,000 plant limit stays. About 447,000 plants are detected. Those that look smallest from launch and landing are dropped first.
4. `resample_site --source auto` uses LiDAR HD when its tiles are present, else RGE ALTI. `--source rge` forces the old source.
5. Plants are drawn at their measured size. The former enlargement (15% in height, 20% in width) is removed.
6. The WindNinja wind grids are kept. At their 20 m input scale the new ground differs by 0.41 m RMS (5.8 m at most, on cliffs), and they store wind by height above ground on a 50 m grid.

## Consequences

| Check | RGE ALTI | LiDAR HD | FFVL |
|---|---|---|---|
| Launch elevation | 251.22 m | 251.45 m | 251 m |
| Landing elevation | 109.78 m | 109.86 m | 109 m |

- The Unreal landscape matches the simulation terrain within 0.4 cm at its vertices and 2.9 cm RMS between them. That gap is larger on ledges, because the Unreal cells are 1.29 m.
- The P1 reference altitudes did not move (290.614 m and 255.888 m, tolerance ±0.01 m).
- Ground runs meet real bumps. Wind does not react to ledges smaller than the wind grid.
- Bushes in the photo appear 1 to 2 m north-west of their LiDAR position. The shift grows with height, which points to their shadows in the photo and not to a mapping error.
- Scrub under 0.6 m has no 3D plant.

## Reproduce

Give `--windninja-dem` a scratch path. The default would replace the DEM behind the existing wind grids.

```powershell
uv run python -m tools.site_pipeline.acquire_lidar
uv run python -m tools.site_pipeline.resample_site --windninja-dem build/wn_check.tif
uv run python -m tools.site_pipeline.build_p1_site
./scripts/unreal.ps1 generate-p1
uv run pytest tests/test_ign_pipeline.py tests/test_p1_terrain_vegetation.py
```
