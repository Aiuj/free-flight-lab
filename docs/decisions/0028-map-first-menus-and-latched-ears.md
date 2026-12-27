# ADR-0028: Map first, a page for each site, and ears that stay folded

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-A16) |
| Scope | `WindSimPages`, `WindSimFlightPawn`, `WindSimHUD`, `WindSimRegionMap`, `WindSimVrControls` |
| Amends | [ADR-0010](0010-p2-vr-comfort-input-and-tracking-loss.md) item 9, [ADR-0025](0025-start-page-region-map-and-saved-choices.md) items 3 and 5 |
| Review date | P4 exit, after the owner's check |

## Context

The start page mixed the site, the wing, the air and the aids in one list of 21 rows. Nothing in the game showed what each button does. Big ears needed a held button, which left no free hand for the speed bar and the harness on some controllers. The owner asked for the map first, a menu for each site, a picture of the controllers, and a descent on ears with the bar and the harness together.

## Decision

**Pages**

1. The main menu is the map with a short introduction, the pilot, the wing and the harness. A click on a site shows its launches. A click on a launch opens the page of the site.
2. The page of the site holds everything about the flight: start, guide, route, rotor alert, air, controllers. The launch and the chosen wing show behind it. The level of the site loads before this page, not at the take-off.
3. Esc, B, and gamepad B always go back one step: controllers, page of the site, launches, whole map, then the paused flight. Going back never starts a flight and never resets the choices. R still gives the default values.
4. The flight menu links to both pages. It lost the rows for the wind preset, start, wing, pilot and harness, which live there now.
5. The controllers page shows Quest 3, gamepad and keyboard. One list of controls (`WindSimPages::GetControls`) feeds it.
6. The screen and the headset draw the same pages with the same code. In the headset a beam from the right controller points at the page or at a pin, and the trigger presses. The stick and A still work alone.

**Descent on big ears**

7. A short press on the ears control (Page Down, LB, right A) keeps the ears folded, and the next one opens them. A press longer than 0.4 s folds them only while it is held, as before. The ground, a B-stall and the reserve open them. Taking the risers by hand is unchanged.
8. A stick pushed into a corner of its round gate now gives the full speed bar and the full weight shift. Before, the corner gave 71 % of each. Nothing changes along the axes or within three quarters of the travel.
9. Leaning with the body in the headset is a setting on the page of the site. It stays off by default, as ADR-0010 asks.
10. Gamepad X now raises the wing on the ground. No gamepad button did it before.

The physics did not change. Ears, bar and weight shift already combined in the simulation.

## Consequences

- One more press between the start and the take-off. *Au demarrage: Directement au decollage* skips both pages.
- Accelerated ears gain little in the model (*estimate*, no source yet). Steady flight without wind:

  | Wing | Trim | Bar | Ears | Ears and bar |
  |---|---|---|---|---|
  | Reference wing: sink, airspeed (m/s) | 1.08, 10.2 | 1.52, 12.0 | 2.08, 8.7 | 2.35, 9.2 |
  | Generic wing: sink, airspeed (m/s) | 1.28, 8.3 | 1.50, 9.9 | 2.77, 8.8 | 2.46, 8.1 |

  On the generic wing the bar reduces the sink, because this wing flies close to the stall on full ears. Tuning needs published or measured data.

## Reproduce

```powershell
./scripts/build.ps1 -Preset win-release
./scripts/unreal.ps1 build
./scripts/unreal.ps1 test    # WindSim.P4.MenuPages, EarsBarAndLean, HeadsetLeanSaved, RegionMap
```

Review shots: `-WindSimPage=map|launches|site|controls`, `-WindSimTab=0..2`, `-WindSimPageVr`, with `-WindSimShot=<file> -WindSimShotHud`.
