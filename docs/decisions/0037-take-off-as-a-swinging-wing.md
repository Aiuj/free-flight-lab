# ADR-0037: the take-off as a swinging wing

- **Status:** in review
- **Date:** 2026-12-30
- **Task:** P4-B20 (owner request: more realistic handling and take-off)
- **Amends:** [ADR-0009](0009-p2-launch-inflation-and-capi-v03.md) (inflation and lift-off), [ADR-0010](0010-p2-vr-comfort-input-and-tracking-loss.md) (lean on the ground)

## Context

A review of the launch after `aece0c4`, measured with a probe on the twelve launches of three sites, found:

- no take-off without wind, on any slope;
- a jump of 1 to 10 m/s in one tick at the lift-off, and 0.30 m in height;
- from 5 m/s of wind, feet that touched again just after the lift-off ended the flight;
- a wing that rose in about 1 s, never overshot, and stayed up for ever without wind;
- a wing drawn behind a pilot who had turned to face it;
- in Unreal: Space or the stick, held for the run, turned into full speed bar at the lift-off; leaning in the headset, now on by default, turned the pilot on the ground; the wing on the ground tilted the wrong way.

In flight the speeds, sink rates, turns and banks were plausible, so no flight coefficient changed.

## Options

1. **Tune the timers of ADR-0009.** Cheap, but the wing still would not answer to air and brakes.
2. **One pendulum for the wing over the pilot**, driven by the air that enters it. A few states, deterministic.
3. **Simulated cloth and lines.** Out of reach without measured data, as in ADR-0009.

## Decision

Option 2, in `ParagliderSport::step_ground`. All values are *estimates*.

- **Rising.** The frequency of the swing grows with the air into the leading edge, from wind and run together. Risers lead the wing, more so in strong wind but not because of the run, and brakes hold it back and damp it. Without air (1.3 to 2.8 m/s) or with deep brakes it comes down. Beyond 0.62 rad ahead it folds (event `canopy_overshoot`).
- **Heading of the wing.** It is separate from that of the pilot, who can turn under it. API 0.11 adds `canopy_yaw_rad` to the telemetry, and the snapshot payload grows to 246 bytes. Older payloads are still read.
- **Laid out in the wind of the first tick.** The game sets the chosen wind after it creates the session. With the wind of the scenario, the wing at Entrevernes lay in front of a pilot who ran off without it.
- **Lift-off.** The lift comes from the air on the slope. The feet leave the ground when it exceeds the weight by 15 %, or exceeds it for 0.5 s. Speed and attitude go on, plus a last stride of 0.25 m/s.
- **Touching again** below 4 m after a lift-off is not a landing (event `launch_run_on`). The pilot runs on for up to 2 s by reflex, drawn by the wing.
- **Guided flight.** Below 3.5 m/s of wind the first order is to run while raising the wing, because the wind alone does not raise it.
- **Unreal.** The run held over the lift-off is the speed bar only once released and pushed again. Only sticks and keys turn a standing pilot. The wing is drawn with the simulated swing and heading, and the last swing fades in 0.35 s after the lift-off, in the picture only.

Handing that swing over to the simulated surge was tried and dropped: it changed the reference soaring flights for a gain that is mostly visual.

## Results

Run at full speed with 10 % brake, each launch facing the wind (Ryzen 9 9950X, 1000 Hz):

| Wind | Lift-off after | Jump in speed |
|---|---|---|
| 0 m/s | 4 to 11 s | 0.3 m/s or less, 2.0 at Les Vernis (Aiguines), where the ground drops away |
| 1.5 m/s | 3 s | 0.3 m/s or less |
| 3 m/s | 1.9 s | 0.3 m/s or less |
| 5 to 7 m/s | 1.1 to 1.3 s | 0.3 m/s or less |

The time includes raising the wing. A player who holds the risers all the way, with no brake or with 10 %, flies clear of all twelve launches from 0 to 7.5 m/s without a fold, if running from the start. Below 3 m/s, nobody takes off without running first.

## Changes to existing tests

Every change follows from the new behaviour, none widens a tolerance on the flight:

- `test_ground_launch_inflation_abort_and_replay` starts from a slope of 20 degrees with 4 m/s of wind instead of flat ground with 6 m/s. A glider now does not land at the spot of its own lift-off. The wing takes longer to come down after an abort, so that wait is 2.2 s instead of 1.5 s.
- `test_p2_capi_launch_to_landing_synthetic` flies on until the landing, about four minutes, instead of 10 s. The flight falling back beside the launch was the old fault. Both compared runs use the same commands.
- New: `test_launch_behaves_like_a_wing` and `WindSim.P4.LaunchFeel`.

## Consequences

- Recordings made with a take-off on an older version do not replay to the same hash.
- No pilot has judged these values. The checklist is in [flight-handling.md](../setup/flight-handling.md#checklist-for-the-take-off-owner).
- Limits: no tangled lines, no pilot dragged by strong wind, and one swing for the whole wing.
