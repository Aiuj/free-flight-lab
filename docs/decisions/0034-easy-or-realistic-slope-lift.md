# ADR-0034: Easy or realistic slope lift

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-B11) |
| Scope | `libwindsim/world` (synthetic soaring wind), wind key `slope_lift`, air page of the game |
| Amends | [ADR-0033](0033-wakes-of-mountains-and-guidance-apart-from-the-air.md) (open question on slope lift) |
| Review date | P4 exit, after the owner's flights |

## Context

The slope lift of the game is well above that of WindNinja on the same relief. The owner asked for a setting: one value close to WindNinja, and an easier one to stay up without trouble.

## Decision

1. **A row *Ascendance de pente / Slope lift* on the air page**, with two choices. It is saved, a preset or another site keeps it, and the results of the two are kept apart.
2. **Easy stays the default.** Its numbers do not change, so earlier flights, routes and results are unaffected.
3. **Realistic is fitted on WindNinja**, not computed by it during the flight. It also works in the Verdon, which has no computed wind, and keeps the rotors, thermals and gusts.
4. **The realistic values belong to the simulation** (`"slope_lift": "realistic"`), so that a test compares them with WindNinja.

| | Easy | Realistic |
|---|---|---|
| Gain: vertical wind for each unit of slope and wind | 2.5 | 1.0 |
| Limit, as a share of the wind | 0.72 | 0.60 |
| Height over which the lift fades | 165 m | 300 m |

## Result

Fitted on 8 directions at La Romanière and Annecy, up to 400 m above the ground. A gain of 1 is also what air that follows the ground would do. The test measures the lift that one place in ten exceeds, 60 m above the ground, in a wind of 6 m/s:

| Site | WindNinja | Realistic | Easy |
|---|---|---|---|
| La Romanière | 1.03 m/s | 1.16 m/s | 2.50 m/s |
| Annecy | 1.75 m/s | 1.98 m/s | 3.14 m/s |

In realistic lift, the autopilot finishes 17 of the 20 routes in the Stable mode (wind 2.5 m/s). It misses the level 1 route and *vers-les-gorges* at Moustiers, and the *Grand tour du lac* at Annecy, where it circles until the time limit. The routes stay rated for the easy lift.

## Consequences

- Realistic lift is weaker near the slope and reaches higher than the easy one.
- Above about 250 m, WindNinja still gives more lift than both, up to 400 m. A stronger value there has no other evidence.
- **P4-B14 adjustment (2026-12-29, *estimates*)**:
  - The 30 m AGL vertical lift damping (`surface_layer`) now applies to flat/gentle ground; steep windward slopes keep dynamic lift down to ~6 m AGL (and similarly for lake/slope breezes in `breeze.cpp`).
  - Upper ridges and cliff lips (convex relief) get a near-relief compression boost (+45 % crest prominence decaying over 70 m, +16 % steep face decaying over 40 m) and un-diluted approach slope close to the lip. At 60 m AGL in 6 m/s wind, `site_air` measures 1.23 m/s at La Romanière (vs 1.03 WindNinja) and 2.12 m/s at Annecy (vs 1.75 WindNinja); autopilot finishes 18 of 20 routes in realistic mode.
  - Procedural deterministic mini-thermal bubbles (36–56 m radius, +0.55 to +1.20 m/s core, fading above ~520 m AGL) detach from sun-warmed terrain when convection is active, stronger on slopes/crests and starting above the flat-ground landing layer (15–50 m AGL on flat ground, 0–18 m AGL on steep slopes).
- All values are *estimates*. WindNinja is a model too, and no flight has confirmed them.

## Reproduce

```powershell
./scripts/build.ps1 -Preset win-release
. ./scripts/env.ps1; . ./scripts/dev-env.ps1
ctest --preset win-release -R site_air --verbose
./build/win-release/libwindsim/tests/windsim_test_route_flights.exe annecy-planfait realistic
```
