# ADR-0024: Rotors behind small relief, one-sided collapses and the danger display

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-A10) |
| Scope | `libwindsim/world` wind, `libwindsim/sports/paragliding` 0.6.0, `WindSimUE` display |
| Amended by | [ADR-0033](0033-wakes-of-mountains-and-guidance-apart-from-the-air.md) (length and height of the wakes) |
| Review date | P4 exit, after the owner's flight |

## Context

The owner flew behind the crest of the launch of La Romanière and met no rollers and no collapse. On the real site there are. Three causes were found:

1. The ground behind that crest drops by only some 20 m. The wake of [ADR-0017](0017-surface-layer-columns-rotors-and-flight-end.md) closed along a slope of 0.16 from the crest, below the ground there, so the model saw no shelter.
2. The *Light* air of the Stable mode, meant for learning, removed all rotors, whatever the wind.
3. The coils that show the rollers belong to the aerology view, which is off by default.

## Decision

1. **Longer wake.** The flow leaves a crest upwards, in proportion to the slope that faces the wind. The wake then closes along a slope of 0.12, and relief is probed up to 930 m upwind. The rotor also stirs some air above the wake. A depth of 3 m is enough for a weak rotor.
2. **Rotor speed follows the wind.** The vertical speed of the rolls is 0.45 times the wind, instead of a fixed 2.35 m/s.
3. **Light air keeps its rotors in a real wind**, from 4 m/s (14 km/h). Below that they stay off for learning. The switch in the aerology page still removes them.
4. **One-sided collapses.** The half-wing opposite a folded side keeps its air (0.25 rad of help on its angle of attack), so rotors give more asymmetric and fewer frontal collapses.
5. **Danger display**, only from what the simulation already knows:
   - red coils show the rollers around the pilot even without the aerology view,
   - the moving map shades the lee zones red,
   - a banner tells of rollers up to 10 s ahead, then of being inside, then of danger,
   - the edge of the screen glows red. In the headset a strip of text does this.

   A menu row turns the whole display off. A real pilot has no such instrument.

The display reads the simulation and never changes it. The test `WindSim.P4.RotorAlert` compares the replay hashes.

## Values (all *estimates*)

Behind the crest of La Romanière, 24 starts in 12 places at 30 and 60 m above the ground, 35 s each, light EN-B 24, `win-release`:

| Wind | Folded by more than 20 % | By more than 50 %, hands up | By more than 50 %, active brakes |
|---|---|---|---|
| 2.5 m/s (9 km/h) | 0 | 0 | 0 |
| 4.5 m/s (16 km/h) | 23 | 2 | 0 |
| 6.5 m/s (23 km/h) | 24 | 24 | 24 |
| 8.3 m/s (30 km/h) | 24 | 24 | 24 |

No measured data was used. A pilot has to judge whether 16 km/h is already too rough, or 23 km/h too severe.

## Consequences

- Older recordings through a lee side do not replay with this version, hence 0.6.0.
- Flights in front of the relief do not change. The autopilot still finishes every route.
- Computed WindNinja fields still have no rotors. Flights in them show neither rollers nor an alert.

## Reproduce

```powershell
./scripts/build.ps1 -Preset win-release
ctest --preset win-release -R "paragliding.6dof|world|thermals"   # small crest, light breeze, light air
./scripts/unreal.ps1 test                                          # WindSim.P4.RotorAlert
```
