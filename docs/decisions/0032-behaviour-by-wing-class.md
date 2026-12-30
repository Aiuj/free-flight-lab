# ADR-0032: Handling, collapses and spirals depend on the class of the wing

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-A21) |
| Scope | `libwindsim/sports/paragliding` 0.7.0, sheets `generic-en-a-24` and `generic-en-c-24` |
| Amends | [ADR-0031](0031-guide-path-and-wing-classes.md) (wings of each class), [ADR-0017](0017-surface-layer-columns-rotors-and-flight-end.md) (spiral) |
| Review date | P4 exit, after the owner's flights |

## Context

The owner asked for wings that differ by class: an EN-C much more agile and quicker to react than an EN-A, with other effects in turbulence, collapses and spirals. Measured with the same controls and the same air, the three wings were almost alike. The EN-A even folded in a weaker gust than the EN-B.

## Decision

1. **A block `class_behaviour_estimate` in the wing sheet** holds factors against the EN-B. A sheet without it flies as before, so both EN-B wings keep their exact state hashes.
2. **Handling**: `steering_authority` scales the turning moments of the brakes and the weight shift. It gives way to the spiral factors as soon as a spiral starts.
3. **Collapses**: how much margin before a side folds, how large and fast the fold is, how fast it reopens without the brakes, and how much it turns the wing. The action of the brakes on reopening is the same for all, so it matters most on the EN-C.
4. **Dive of the canopy** in rough air: gain and damping.
5. **Spiral**: time to enter, sink (yaw), load (roll), time to come out, and the control below which it ends by itself.
6. **One test limit changed.** A 360 on the brake alone had to sink at 7.8 m/s or more on every wing. That figure is what the owner expects from their EN-B. They asked for other spirals by class, so the floor is 7.0 m/s for the EN-A only. The EN-C stays inside every earlier limit, which keeps its spiral moderate.

## Result

All values are *estimates*, compared with no real wing. 85 kg of pilot and harness, `win-dev`, `windsim_test_wing_classes`:

| Same controls, same air | EN-A | EN-B | EN-C |
|---|---|---|---|
| 20° of bank, half brake and weight shift | 5.3 s | 3.1 s | 2.2 s |
| Turn reversal, to 20° on the other side | 7.9 s | 6.7 s | 4.1 s |
| Gust that folds a fifth of one side | 3.5 m/s | 2.75 m/s | 2.0 m/s |
| Collapse of one side in a 5 m/s gust, hands up: reopened after | 1.6 s | 2.7 s | 3.5 s |
| Same, with 30 % brake after the gust | 1.4 s | 1.8 s | 2.5 s |
| Same, hands up: turn, dive of the canopy | 28°, 14° | 32°, 25° | 42°, 31° |
| Lee rotor in 4.5 m/s, hands up: time folded | 28 % | 77 % | 99 % |
| Spiral, brake and weight: 7 m/s of sink after | 10.2 s | 9.0 s | 7.8 s |
| Steady sink and load | 10.5 m/s, 2.65 g | 10.7 m/s, 2.71 g | 11.0 m/s, 2.78 g |
| Controls released: height lost before normal flight | 9 m | 10 m | 18 m |
| Brake eased to 60 %: sink 10 s later | 1.4 m/s | 2.6 m/s | 3.8 m/s |

## Consequences

- The steady sink and load of a spiral differ little. The entry and the exit differ much more.
- In a strong rotor, every wing stays folded. An EN-A folds less, but it does not make a lee side flyable.
- Cravats, line twists and a wing that never leaves the spiral by itself are not modelled (P7).
- A recording names its sheet by checksum. Flights recorded with the earlier EN-A or EN-C sheets do not replay with the new ones. EN-B flights still do.

## Reproduce

```powershell
./scripts/build.ps1 -Preset win-dev
./build/win-dev/libwindsim/tests/windsim_test_wing_classes.exe
./build/win-dev/libwindsim/tests/windsim_test_paragliding.exe
```

## Collapse onset, 2026-12-30

All wings retain their individual pressure margin, surge and reopening. The common onset test now requires an incidence deficit and sufficiently disturbed flow. The estimated intensity threshold is 0.45, dropping to 0.25 in a terrain rotor with gust amplitude at least 1 m/s. A thermal edge or wake must also unload the tip or produce a rapid loss of vertical wind. Its threshold decreases from 1.05 at 60 m AGL to 0.55 at 160 m AGL. Thermal edges can still pitch the canopy below that height. These are tuning parameters for the simulated wind field, not real flight limits.
