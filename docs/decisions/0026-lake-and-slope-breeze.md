# ADR-0026: Lake and slope breeze, and terrain wind for Annecy

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-B1) |
| Scope | `libwindsim/world/breeze`, `windsim.h` 0.10.0 (`"breeze"` in a wind), `tools/windninja/library.py`, two scenarios |
| Review date | P4 exit, after the comparison with local flights (P4-B2) |

## Context

The wind of Annecy had no breeze of the lake and no wind solved over its relief. On a sunny afternoon both decide where one can soar and how strong the wind is at Perroix and Doussard.

## Options for the breeze

1. **WindNinja's diurnal model.** One solve per hour, month and wind, each about a minute, and it covers 2.4 km around the launch, not the lake.
2. **A mesoscale model.** Out of reach offline on a player's machine.
3. **A field worked out from the lake outline and the relief.** Chosen. It costs nothing at run time and covers the whole site.

## Decision

1. The breeze is added to any other wind. A wind without `"breeze"` keeps its values and its replay hash.
2. **Lake.** It pushes away from the lake, strongest on the shore, up to 3.5 m/s in a layer of 600 m. Ground that rises between a place and the lake holds it back.
3. **Slopes.** Air climbs slopes that face the sun, up to 2 m/s in a thin layer.
4. **Time.** Hour, month and strength are inputs. The breeze is best in mid-afternoon, and weakly reversed at night and in the early morning.
5. It is smooth. Thermals, gusts and rotors come from the other wind.
6. The breeze is an option of the air settings, off by default, and only where the site has a lake.
7. **Terrain wind.** The WindNinja library of a far site is solved in the UTM zone of its longitude (32 for Annecy). It holds 16 directions at 6 m/s. Outside its 2.4 km square the values of the edge go on.

All speeds, depths and hours are *estimates*. No measurement at Annecy supports them.

## Consequences

- The breeze does not follow the bends of a valley, and does not slow when the main wind blows against it.
- Solved wind has no rotors, so flights in it show no rollers.
- A site needs `sites/<id>/wind/library.json` for the terrain wind. Without it the game uses the simple ridge wind.

## Reproduce

```powershell
uv run python -m tools.windninja.library --site annecy-planfait   # about 16 minutes
./scripts/build.ps1
build/win-release/apps/windsim-cli/windsim-cli.exe run --scenario scenarios/annecy-planfait-p4-lake-breeze.json
```
