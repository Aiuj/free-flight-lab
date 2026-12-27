# ADR-0022: Large sites, their far area and the choice of site

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 |
| Scope | `tools/site_pipeline/`, `libwindsim/world`, `unreal/WindSimUE` |
| Review date | P4 exit, after the owner's flight and the comparison with local tracks |

## Context

Every site has a detailed square of 5.2 km ([ADR-0018](0018-site-level-of-detail.md)). A tour of Lake Annecy needs about 21 km: ground to collide with, thermals, trees and a photo far outside that square. Building all of it at full detail would mean about sixteen squares of data and video memory. The game also loaded La Romanière by name.

## Options

1. **Full detail everywhere.** Best image, but too much data and memory for the RTX 4070/5070 target.
2. **Unreal World Partition with streamed tiles.** Scales further, but needs many generated assets and a new collision path. Worth revisiting for a third or larger site.
3. **One detailed square plus a coarser far area.** Chosen. The pilot is close to the ground mainly at Planfait and Perroix, which are inside the square.

## Decision

1. A site definition may add a `far` block. The far area is a whole number of 5.2 km blocks around the detailed square, 20.8 km in total for Annecy.

   | Zone | Ground | Photo | Trees |
   |---|---|---|---|
   | Detailed square, 5.2 km | LiDAR HD, 1 m | 20 cm | Measured one by one |
   | Far area, 20.8 km | LiDAR HD at 2 m, stored at 5 m | about 1.3 m | Measured from LiDAR HD, loaded within about 2.5 km of the camera |
   | Horizon, about 100 × 80 km | 50 m data, drawn at about 208 m | 25 m | None |

2. The simulation uses the same two grounds, so a landing at Doussard or on the Semnoz collides with the ground that is drawn, within the difference between 5 m tiles and the landscape mesh.
3. The lake is flat at its measured level. Its bed is lowered in the drawn ground only, so the water covers it.
4. Tree species come from IGN BD Forêt V2 and height above sea level. Beech and other broadleaves grow low, spruce and fir higher, nothing above the tree line (*estimate*). Roofs from BD TOPO are not taken for trees.
5. The Unreal map decides the active site. The start menu lists the sites whose map exists. La Romanière stays the default, as the design asks until the route test and local comparison.
6. Other launches of a site are starting points of the same session. They do not need their own scenarios.
7. Hidden trees are found with the depth buffer (`r.HZBOcclusion=1`) instead of one query per group of trees.
8. Planned thermals out of reach of the wind model are skipped instead of failing the load.

## Consequences

- La Romanière's thermals and routes regenerate byte for byte.
- The wind at Annecy is a uniform wind with the terrain effects of the simulation. There is no WindNinja library and no lake or valley breeze yet.
- Libre mode is not offered at Annecy, because its generic thermals are placed for La Romanière.
- Ground seen from close by outside the square is blurred, for example on the landing at Doussard.
- Buildings exist only in the photo.

## Reproduce

```powershell
uv run python -m tools.site_pipeline.build_site --site annecy-planfait --verify-only
uv run python -m tools.thermals.build --site annecy-planfait
uv run python -m tools.routes.propose --site annecy-planfait
./scripts/unreal.ps1 build
./scripts/unreal.ps1 generate-site -Site annecy-planfait
```
