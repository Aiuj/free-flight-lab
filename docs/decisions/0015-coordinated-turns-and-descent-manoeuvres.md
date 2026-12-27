# ADR-0015: Coordinated turns and descent manoeuvres

| Field | Value |
|---|---|
| Status | Awaiting review. The spiral, full stall and spin limits are superseded by [ADR-0016](0016-spiral-stall-and-spin.md) |
| Stage | P3 follow-up (`P3-canopy-dynamics`), brings part of P7 forward |
| Scope | `libwindsim/sports/paragliding` 0.3.0, command schema v2, C API v0.6.0, `WindSimUE` wing and controls |

## Context

The owner reported that the wing stays flat overhead in steep turns, where a real one moves out to the side. There were two separate causes.

1. **Simulation.** At full brake the wing turned at 45 deg/s with about 20 degrees of bank. That rate needs about 48 degrees at that speed, so the glider was skidding.
2. **Headset view.** The VR rig is levelled for comfort. The wing was attached to it, so even the bank that was simulated never appeared in the headset.

## Decision

1. Keep one rigid 6-DOF body. The side force of a sideslip now acts high up, near the wing, so a skid rolls the wing into the turn. Pitch damping acts only on the difference from the pitch rate of the steady turn.
2. The VR seat stays level. The wing, risers and lines carry the real attitude relative to it. The carabiners and the brake handles stay in the seat frame. *Superseded on 2026-12-23 at the owner's request:* only the view stays level. The pilot, harness, carabiners and brake handles now carry the real attitude too, so the pilot hangs in line with the lines. Comfort in the headset is still to be checked by the owner.
3. The pilot's swing under the wing is a damped output for display. It does not act back on the flight.
4. Big ears, B-stall and reserve are commands in schema v2. Recordings in schema v0 and v1 still play.
5. The exit from a B-stall is an explicit recovery to normal flight in the model, not a result of the section polars.

## Values (all *estimates*)

| Item | Model |
|---|---|
| Full brake | 43 to 45 degrees of bank |
| Full brake and weight shift (before 0.4.0) | 50 to 52 degrees, 1.5 to 1.7 g, 3 to 4 m/s sink, sideslip under 5 degrees |
| Big ears | Area -25%, sink 2.0 to 3.0 m/s |
| B-stall | Sink 7.6 to 7.8 m/s, forward surge of about 17 degrees on release |
| Reserve | Open after about 2.7 s, sink about 5.3 m/s |

The turn figures hold at 300, 1500 and 3200 m on both wings.

Sources: Benedetti, *Paragliders Flight Dynamics*, UFMG, 2012, for the equations. [DHV test data](https://service.dhv.de/db3/muster/safetyclass/id/-3218?lang=en) gives 8 to 10 m/s for a B-stall on one wing. The [Nova Mentor 5 manual](https://www.manualslib.com/manual/1391669/Nova-Mentor-5.html?page=33) describes big ears. No measured bank angles were found, so the steep turn follows from the balance of forces in a coordinated turn and still needs a pilot's judgement or flight tracks.

## Consequences

- The two reference altitudes of the legacy P1 regression moved from 290.613 m and 255.888 m to 291.286 m and 256.381 m. That flight starts with a 6 m/s sideslip, which now banks the wing. The ±0.01 m tolerance is unchanged.
- A nose-down spiral dive (8 m/s of sink and more, 3 g and above) is **not** modelled. It needs the two-body model of the design and belongs to P7.
- Full stall, spin entry, cravats, ears with speed bar limits and reserve faults such as twists are not modelled.
