# ADR-0016: Spiral dive, full stall and spin on the rigid model

| Field | Value |
|---|---|
| Status | Awaiting review. Point 3 amended by [ADR-0017](0017-surface-layer-columns-rotors-and-flight-end.md): the brake alone also starts a spiral |
| Stage | P3 follow-up (`P3-spiral-stall-spin`), brings part of P7 forward |
| Scope | `libwindsim/sports/paragliding` 0.4.0, C API v0.7.0 (telemetry only), `WindSimUE` wing, messages and start modes |

## Context

[ADR-0015](0015-coordinated-turns-and-descent-manoeuvres.md) left out the spiral dive, the full stall and the spin and expected them to need the two-body model. The owner asked for them now.

## Decision

1. Keep the rigid 6-DOF body. Three states are added: flow separation of the left half, of the right half, and spiral engagement. They are part of the state hash and the replay.
2. **Separation.** A half-wing separates when its brake passes a limit that rises with the wing's speed averaged over about 1.4 s and corrected for load and air density. The delay lets a short landing flare or a quick reversal pass. Past 35% the separation completes by itself and lasts until that brake is raised above 45% travel. Both halves separated is a full stall. One alone is a spin.
3. **Spiral.** It engages when full brake and weight shift on the same side are held past about 38 degrees of bank. Steering then keeps growing up to 18 m/s and part of the rotation damping goes away. It ends when the controls are released.
4. **Exits.** Raising the brakes flies the wing out through the same explicit recovery as the B-stall, after a forward surge.
5. No new command. The manoeuvres come from the brakes and the weight shift, as on a real wing.
6. The simulation reports `spiral_dive`, `full_stall`, `spin` and `flight_recovered` once each.

## Values (all *estimates*)

Still air, both wings, starting at 300, 1500 and 3200 m.

| Manoeuvre | Result |
|---|---|
| Spiral, controls held 25 s | Sink 10 m/s, 72 to 76 deg/s, 2.6 to 3.0 g, nose 33 to 40 degrees down, 20 to 24 m/s |
| Full stall | Sink 8.0 to 9.4 m/s |
| Spin | Sink 6.6 to 7.4 m/s, at most 121 to 154 deg/s |

No measured data was used for these figures. They need a pilot's judgement or flight tracks before anyone relies on them.

## Consequences

- Full brake with weight shift used to be a steep turn. It is now a spiral dive after 6 to 8 s. The tests that held it for longer were changed for that reason: the steep turn tests now use full brake alone, and the bounded control test allows 25 m/s and 14 s to settle after a spiral.
- The snapshot payload grows from 204 to 228 bytes. Older sizes still decode.
- On the light EN-B 24 file the spiral carries 12 to 16 degrees of sideslip. A coordinated spiral would have almost none.
- On release the wing climbs strongly as it trades speed for height. Pilots bleed that speed off progressively.

## Not modelled

Wing and pilot moving separately, line twists, cravats, collapses after a stall released at the wrong moment, a spiral that stays locked after release, and pilot blackout. The two-body model remains the plan for P7.
