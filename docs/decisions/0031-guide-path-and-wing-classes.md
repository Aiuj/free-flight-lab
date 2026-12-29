# ADR-0031: The way to fly as arrows, and one wing for each class

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-A20) |
| Scope | `WindSimGuide`, `WindSimGuidePathActor`, `WindSimCanopyComponent`, `equipment/paragliding` |
| Amended by | [ADR-0033](0033-wakes-of-mountains-and-guidance-apart-from-the-air.md) (item 1: the arrows no longer need the aerology) |
| Amends | [ADR-0027](0027-flight-trace-and-standalone-package.md) (guided flight), [ADR-0019](0019-open-source-with-donations.md) item 2b (livery) |
| Review date | P4 exit, after the owner's check |

## Context

The owner had not noticed the guided flights, which only spoke in one line of text. They asked to see the way to follow when the aerology is shown. They also asked for colours closer to their own light EN-B wing, a cross-country EN-C and a school EN-A.

## Decision

1. **Arrows with the aerology only.** `Y` (left X in VR) shows them with the wind and the thermals. No new key, and a flight without aids stays bare.
2. **The guided flight** shows what its orders will ask: magenta to the turning place, violet turns to lose height, white for the final into the wind. The way uses the same constants as the orders and the wind at the pilot. It is an *estimate*.
3. **A route** shows its legs: magenta to the next beacon, blue for the rest. Between beacons the height is only a line above the ground. It does not say where to climb. The guided flight wins when both are on, since its orders are on the screen.
4. **The way stays in place.** It is planned again only at a new step, or when the pilot is more than 80 m away from it.
5. **Far arrows are drawn larger**, up to five times, or they vanish after a few hundred metres.
6. **Livery of the light EN-B.** Magenta, gold and white in large swept panels (`swept_panels`). The colours follow the owner's wing. The drawing is our own, with no logo or name. *Relief* moves to the EN-C.
7. **Two generic wings**, `generic-en-a-24` and `generic-en-c-24`. They copy no product, and all values are *estimates*.

## Wings in still air

85 kg of pilot and harness, `win-dev`:

| Sheet | Trim | Sink | Glide | Full bar |
|---|---|---|---|---|
| `generic-en-a-24` | 34.8 km/h | 1.13 m/s | 8.5 | 40.8 km/h |
| `light-en-b-24` (unchanged) | 35.8 km/h | 1.04 m/s | 9.5 | 42.7 km/h |
| `generic-en-c-24` | 37.6 km/h | 1.01 m/s | 10.3 | 49.8 km/h |

Both new wings pass the tests of the others: turns, spiral, stall, spin, ears, B-stall and reserve.

## Consequences

- Collapses did not depend on the class in this version. Superseded by [ADR-0032](0032-behaviour-by-wing-class.md).
- The name of the light wing changed with its livery. Route times are compared by name, so its earlier records no longer count as the time to beat.
- The standalone package offers all these wings. `generic-en-b-24` stays its default.

## Reproduce

```powershell
./scripts/build.ps1 -Preset win-dev
./build/win-dev/libwindsim/tests/windsim_test_paragliding.exe
./scripts/unreal.ps1 build
./scripts/unreal.ps1 test    # WindSim.P4.GuidedFlight, WindSim.P3.CanopyShape
```

Review shots: `-WindSimWing=<id>`, `-WindSimGuide`, `-WindSimRoute=<n>` and `-WindSimFlow`, with `-WindSimSkipIntro` and `-WindSimShot=<file>`.
