# ADR-0033: Wakes that fit mountains, and guidance shown apart from the air

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-B10) |
| Scope | `libwindsim/world` (synthetic soaring wind), Unreal display of the air and of the guidance |
| Amends | [ADR-0017](0017-surface-layer-columns-rotors-and-flight-end.md) and [ADR-0024](0024-rotors-behind-small-relief-and-danger-display.md) (rotors, display), [ADR-0031](0031-guide-path-and-wing-classes.md) (way to fly) |
| Review date | P4 exit, after the owner's flights |

## Context

The owner asked for a check of wind, rotors and thermals on the relief of every site. They also reported that guided flight showed rotors but not the wind, and large columns nobody could explain.

The rotor model was tuned on the small crests of La Romanière. Behind the mountains of Annecy and the Verdon it looked too short a way upwind (930 m). Rotors stood up to 562 m above any relief upwind, stopped abruptly, and slopes in the lee kept their full wind and lift.

## Decision: the air

1. **The wake is searched up to 2650 m upwind**, with 23 probes. It fades between 1800 and 2650 m.
2. **The flow separates only where the slope turns enough** at the crest. A gentle hill makes no rotor.
3. **The mixing layer above the wake is capped** at about 105 m, so that a rotor stays near the height of the relief that makes it.
4. **Deep in a wake the air is calmer.** The rollers are strongest near the top.
5. **Sheltered slopes** get less wind and lose up to 90 % of their slope lift, also with the rotor switch off.
6. **A thermal that starts inside a rotor** is torn and loses up to 60 % of its strength.
7. **A test keeps it so**: `windsim_test_site_air` goes over the ground of every site through the C API.

Every value is an *estimate*.

## Decision: the display

1. **The air button shows the air only**: wind, slope lift, thermals and rotors. Thermals and the nearest rotor carry a sign with their name.
2. **The guidance shows whenever a guided flight or a route is on**, with or without the air. It never uses the colours of the air: magenta for the way and the goal, violet to lose height, white for the final.
3. **The large cages around turnpoints are gone.** The next goal has a sign with what to do there and its distance, a thin mast and a ring on the ground. Only the next goal and the one after it show.
4. **Arrows tilt towards the pilot**, so that they never look like bars, and thin out with distance.
5. **A legend** names the colours in use, one row for the way and one for the air.
6. **Danger warnings keep priority** over the guidance.

## Result

Worst case over 8 wind directions, measured by the audit:

| Rotor top above the relief upwind | Before | After |
|---|---|---|
| Annecy | 562 m | 128 m |
| Moustiers | 444 m | 124 m |
| Aiguines | 427 m | 119 m |
| La Romanière | 140 m | 97 m |

| Other checks | Before | After |
|---|---|---|
| Slopes with lift inside a rotor, wind 5 m/s | 6 to 8 % | about 1 % |
| Same, 9 m/s | 8 to 9 % | 3 to 4 % |
| Largest jump of the wake over 20 m of ground, away from the map edge | up to 1040 m | 180 m |
| Annecy, east wind, rotors off: mean wind (WindNinja gives 1.3 m/s) | 6.0 m/s | 2.9 m/s |

Every launch, in its own wind, has no rotor and rising air.

## Consequences

- A flight recorded through sheltered air by an earlier version does not replay identically.
- The wind costs more to compute: the route flights of La Romanière take 2.6 times longer in the autopilot test, still about 55 times faster than real time.
- **Slope lift is 1.4 to 2.5 times that of WindNinja, or more.** It was left alone because it changes the handling and the routes. It became a setting in [ADR-0034](0034-easy-or-realistic-slope-lift.md).
- The Verdon has no computed wind to compare with. The computed WindNinja winds still have no rotors.

## Reproduce

```powershell
./scripts/build.ps1 -Preset win-release
. ./scripts/env.ps1; . ./scripts/dev-env.ps1
ctest --preset win-release -R site_air
./scripts/unreal.ps1 test
```
