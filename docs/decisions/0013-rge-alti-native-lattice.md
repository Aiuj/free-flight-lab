# ADR-0013: Rebuild smooth terrain from the native IGN elevation samples

| Field | Value |
|---|---|
| Status | Proposed (2026-12-22), awaiting review |
| Stage | P3 follow-up |
| Scope | `tools/site_pipeline/resample_site.py`, all terrain derived from it |

## Context

Slopes at La Romanière looked like stairs: flat for about 4.7 m, then a step of 1 to 1.5 m. The simulation and the Unreal landscape share this surface, so ground runs crossed the steps too.

The nine GeoTIFFs downloaded from the IGN WMS-R service already contain the steps. The service enlarges a coarser grid to the requested 1 m pixels by nearest neighbour. The coarse grid is the finest level of IGN's geographic tile pyramid, with cells of 360/2^23 degrees (about 4.77 m north by 3.46 m east here). In a sample of 400,000 neighbouring pixel pairs, 99.7% changed value exactly where a line of this grid passes and nowhere else.

The product is named "RGE ALTI 1 m". What this service delivers holds about 4 m of real detail.

## Decision

1. `recover_native_samples` detects the grid, takes one value per native cell at its centre, and the resampler interpolates between them with a cubic kernel. No measured value is changed and no new data source is used.
2. Detection is automatic. A source that is really 1 m does not match the grid and keeps the previous path.
3. The WindNinja grids are kept. They store wind by height above ground on a 50 m grid. The 20 m terrain they were computed from differs from the new one by 0.33 m RMS (3.6 m at most, on cliffs).

## Consequences

- Launch elevation 251.16 m → 251.22 m (FFVL 251). Landing 109.76 m → 109.78 m (FFVL 109).
- The two P1 legacy reference altitudes changed and were recorded again, together with the P3 damping change. The ±0.01 m tolerance is unchanged. The ridge gain went from 34.788 m to 34.726 m.
- Detail finer than about 4 m (ledges, boulders, paths) does not exist in this source.

## Option for the owner (approved 2026-12-22, see [ADR-0014](0014-lidar-hd-terrain.md))

IGN LiDAR HD provides a true 0.5 m terrain model under Licence Ouverte v2.0. It would add real ledges and cliff edges. It is a new source, so it needs an entry in `docs/dependencies.md` and the owner's approval first.

## Reproduce

```powershell
uv run python -m tools.site_pipeline.resample_site
uv run python -m tools.site_pipeline.build_p1_site
./scripts/unreal.ps1 generate-p1
uv run pytest tests/test_ign_pipeline.py
```
