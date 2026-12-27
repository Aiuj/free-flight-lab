# ADR-0018: Every site is built at La Romanière's level of detail

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P3 follow-up, prepares P4 |
| Scope | `tools/site_pipeline/`, `unreal/WindSimUE/{Scripts,Source}`, `scripts/unreal.ps1` |
| Review date | P4, when the Planfait package is built |

## Context

The LiDAR HD ground, 20 cm photo and measured plants ([ADR-0014](0014-lidar-hd-terrain.md)) were wired to La Romanière by name. Building another site the same way was not possible:

- Heights above about 655 m were clipped without any error in the 16-bit terrain tiles, and the Unreal landscape stopped at 512 m. Planfait's launch is at 916 m.
- The WindNinja DEM used UTM zone 31. Annecy is in zone 32.
- Tile grids, places, asset paths and the level script named La Romanière.
- A second site would have overwritten La Romanière's photo-tinted plants.

## Decision

1. One definition per site, `tools/site_pipeline/site_defs/<id>.json`, drives download, build and level generation. It holds places and names, not quality settings.
2. The level of detail is fixed for all sites: 5.2 km square, 1 m terrain from LiDAR HD, 4033 landscape, 20 cm photo, measured plants. `site_quality.py` checks it and the build fails when it is not met. There is no lower-detail fallback.
3. Height scales follow the relief: terrain tiles use 0.01, 0.05 or 0.1 m steps, the Unreal Z scale doubles as needed. The launch stays the local origin.
4. Assets tinted by a site's photo live in that site's folder. Generic meshes and surfaces stay shared in `/Game/Generated/Romaniere/`, and La Romanière keeps its asset and map names.

## Consequences

- La Romanière rebuilt with the generic command is byte-identical to the previous terrain, heightmap, photo, land cover and plant files (checked 2026-12-24).
- A temporary second site, using the same coordinates, built and generated its own level without changing La Romanière's site assets. A site at another location has not been built yet.
- Higher relief means coarser height steps (0.05 m tiles for a 1,000 m range), still below the LiDAR's own accuracy.
- The runtime loaded only La Romanière at the time. [ADR-0022](0022-large-sites-and-site-choice.md) adds the choice of site and larger sites.
- Species, colours of the ground detail textures and classification thresholds are Provence-tuned (*estimate* elsewhere).

## Reproduce

```powershell
uv run python -m tools.site_pipeline.build_site --site romaniere-barres-rouges --verify-only
./scripts/unreal.ps1 generate-site -Site romaniere-barres-rouges
./scripts/unreal.ps1 test
uv run pytest tests/test_site_definitions.py
```
