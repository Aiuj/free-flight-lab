# ADR-0017: Wind gradient, thermal columns, lee rotors, engaged 360s and the end of the flight

| Field | Value |
|---|---|
| Status | Awaiting review |
| Stage | P3 follow-up (`P3-realism`) |
| Scope | `libwindsim/world` wind, `libwindsim/sports/paragliding` 0.5.0, C API v0.8.0, `WindSimUE` display, the light EN-B 24 wing sheet |
| Amended by | [ADR-0033](0033-wakes-of-mountains-and-guidance-apart-from-the-air.md) (rotors, sheltered slopes and their display) |

## Context

The owner, who flies, listed seven unrealistic points: a final glide that hardly sinks, thermals shown as laminar wind, smooth air behind the relief, badly drawn big ears, engaged 360s that sink too slowly, no run or wing on the ground after landing, and no crash.

Measurements found four causes for the final glide. Slope lift reached down to the flat landing field. There was no wind gradient. The light EN-B 24 sheet glided at about 12.2 with 0.82 m/s of sink, outside its own reference band (8.5 to 10.8 and 0.95 to 1.30 m/s). Lee rotors only existed when the general turbulence setting was on, and it is off by default.

## Decision

1. **Surface layer** (`"surface_layer": true`). Logarithmic wind profile, roughness 0.3 m, full wind at 50 m. It is thin on a slope that faces the wind, such as a launch. Slope lift needs a real slope, and thermal lift fades to zero at the ground.
2. **Thermal columns.** In the convective mode a thermal is a continuous column from its source on the ground. It widens with height and leans downwind by 0.6 times wind over core speed, at most 40 degrees. Weak pulses rise inside it. This replaces the detached parcels of P3-A3.
3. **Lee rotors** (`"lee_rotor": true`). Rollers lie across the wind in the sheltered air behind the relief, one every 75 m, whatever the turbulence setting. The top runs downwind and the air near the ground can run back to the ridge. They use the existing collapse model, so they shake and fold the wing.
4. **Engaged 360s.** One brake beyond 68 % held for about one and a half turns now becomes a spiral, without weight shift. Weight shift makes it stronger. This amends point 3 of [ADR-0016](0016-spiral-stall-and-spin.md).
5. **End of the flight.** Ground contact starts a landing run, or a crash. The flight ends when the pilot has stopped and the wing is down. A contact is a crash above 4.5 m/s into the ground (7.5 under the reserve), above 13 m/s along it, beyond 46 degrees of bank, on ground steeper than 47 degrees, or when a wing tip touches first.
6. **Launch run.** The pilot now reaches up to 7.8 m/s once the wing carries part of the weight. With 6.5 m/s the wings never left the ground in a light breeze once the gradient was in place, and never in still air even before.
7. **light EN-B 24 sheet.** Profile drag 0.015 to 0.033 and rigging angle 6.5 to 5.4 degrees, to return to its reference band.

Both wind flags are off unless asked for, so older scenarios keep their fields. The Unreal weather settings and the practice scenario use them.

## Values (all *estimates*)

| Quantity | Before | Now |
|---|---|---|
| Sink on final, generic wing, 15 % brake, 4.5 m/s of wind | 0.73 to 0.84 m/s | 1.26 to 1.29 m/s |
| Same with 7 m/s of wind | 0.26 to 0.29 m/s, not down after 120 s | 1.24 to 1.37 m/s |
| light EN-B 24 trim | 0.82 m/s, glide 12.2 | 0.99 to 1.04 m/s, glide 9.5 to 9.8 |
| light EN-B 24, last metres, 8 m/s of wind | not measured | 1.14 to 1.18 m/s |
| Engaged 360s, brake alone, after about 15 s | about 2 m/s | 9.1 to 9.9 m/s (generic), 8.0 to 8.8 m/s (light EN-B 24) |
| Same with weight shift | 10 m/s | 10.8 to 11.2 m/s (generic), 10.5 to 10.6 m/s (light EN-B 24) |
| Crossing the lee of a 120 m ridge in 8 m/s of wind | vario spread 3.2 m/s, no collapse | 11.1 m/s, collapse up to 72 % |

No measured data was used. A pilot has to judge these figures.

## Tests that changed, and why

- **Bounded control:** full brake held for 20 s is now a spiral, so it uses spiral limits. These also rose, from 45 to 50 degrees of pitch and from 60 to 66 degrees of roll, because the spiral is steeper.
- **Settling after a manoeuvre:** full brake alone now gets the longer time that already applied to a spiral with weight shift.
- **Steep turns:** 40 % and 65 % of brake check the coordinated turn. Full brake still has to pass 38 degrees and 1.2 g, now measured as the tilt of the wing, but no longer the coordination and sideslip limits. The spiral carries up to 15 degrees of sideslip on the light EN-B 24.
- **Descending turn:** the turn rate is now the heading rate, not the body yaw rate, which is small in a steep bank.
- **Thermals:** positions and timing follow the columns. The drift of circles with the wind has its own test in uniform wind.
- **Unreal:** the steep turn accepts up to 3.5 g instead of 2.2 g. The light EN-B 24 glide to the landing field may take 200 s instead of 140 s, since it no longer gains from lift over flat ground. The practice wind is checked above the surface layer.

## Consequences

- The snapshot payload grows to 238 bytes. Older sizes still decode.
- `touchdown` in the snapshot now means that the flight is over, not first contact. Use `ground_contact` or the flight phase for the contact.
- Old recordings of the sport do not replay on 0.5.0.
- The generic wing trims at about 8 m/s, below its own reference band. It was not changed here.

## Not modelled

Falling over or being dragged after landing, injuries, trees and other obstacles, wing damage, the wing falling forward, a cascade of collapses in a rotor, and rotors in WindNinja wind fields.
