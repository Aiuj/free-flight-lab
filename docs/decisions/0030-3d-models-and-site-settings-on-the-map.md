# ADR-0030: Site settings on the map, and 3D models in the menus

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-A19) |
| Scope | `WindSimStudio`, `WindSimPages`, `WindSimFlightPawn`, `WindSimRegionMap` |
| Amends | [ADR-0025](0025-start-page-region-map-and-saved-choices.md) (map table of the headset), [ADR-0028](0028-map-first-menus-and-latched-ears.md) items 1 and 5 |
| Review date | P4 exit, after the owner's check |

## Context

The owner reported that the main menu sits too low and hides the map, for example Planfait. They asked for a nicer page where a click on a site opens its options, for the wing and the pilot in 3D, and for real 3D controllers with the action of each button.

By calculation, the menu of the headset reached 13.3° below the eyes and the pin of Annecy stood at 12.2°, so the menu covered it.

## Decision

1. **Headset.** The main menu stands 24 cm above the eyes instead of 12. The map table is smaller (2.6 m instead of 3.4 m) and nearer. `WindSim.P4.MapBelowMenu` checks that every launch of every installed site shows at least 2° below the menu.
2. **One click for a site.** Choosing a site on the map or in the list opens its settings in the right panel: launch, aids, air of the day, compass and take-off. A click on a launch only selects it. The page of the site stays as *All settings, on the spot*.
3. **Studio.** `AWindSimStudio` holds the models far above the site and films them with a scene capture. The pages draw this picture, so the screen and the headset share the code. The studio has its own lights on lighting channel 1 and never touches the simulation.
4. **Wing and pilot** are the components used in flight, so the model always matches the flight. The view comes closer to what the selected row changes. Dragging turns the model.
5. **Controllers are built in code**, like the harness, without any brand. The Touch models of the OpenXR plugin were tried and dropped: they show the ring of the Quest 2, and their black face hides the buttons. They only served to check where the controls are. The shape is an approximation, not a copy of the product.
6. **Labels follow the model.** Each entry of `WindSimPages::GetControls` has a point on the model, projected into the picture each frame. A test keeps both lists the same length.

The keyboard page stays a list.

## Consequences

- One press less between the map and the take-off. *Route* only shows for the loaded site, because routes come with its level.
- The menus render one more view, at every frame on the screen and at most 12 times per second in the headset. Its cost there was not measured.
- The capture is linear (`SCS_FinalColorHDR`). The tone-mapped one crushed the dark colours.

## Reproduce

```powershell
./scripts/unreal.ps1 build
./scripts/unreal.ps1 test    # WindSim.P4.MenuPages, MapBelowMenu, LanguageComplete, RegionMap
```

Review shots, besides those of ADR-0028: `-WindSimPageSite=0..` selects a site, `-WindSimPageRow=0..` a row, `-WindSimTurn=yaw,pitch` holds the model still. Do not add `-unattended`, which skips the menus.
