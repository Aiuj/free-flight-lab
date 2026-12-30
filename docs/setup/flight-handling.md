# Flight handling notes and checklists

> For the maintainer and contributors. **To play, read the [player guide](../player-guide.md)**, which has the current controls.
>
> These are dated notes, oldest first. A later note replaces an earlier one. Many checklists still wait for the owner. All values are *estimates*.

## First handling check, 2026-12-21

At La Romanière, start with **Matin calme** for steady wind and ridge lift. Choose **Après-midi thermique** for convective lift. The default disables gusts and turbulence. Gentle turbulence adds local disturbances. Full turbulence also enables varying wind and gusts. Ridge lift and thermal pulses can change vertical speed with turbulence disabled.

Q or A pulls left, E or D pulls right. A held key takes about 0.95 seconds to reach full brake from trim. Release both grips after launch. In Hybrid or Grab Toggles mode, bring each hand within 18 cm of its own loop and hold the index trigger. Lower the hand to brake, raise it to ease off and release the trigger to let go. The side grip still grabs from any height. In Hybrid mode a trigger press started away from the loop stays analog until released. Switching wind (W on the keyboard) preserves cloudy weather and recalculates the nearby lift markers.

## Thermal practice and incidents

- The loops now rest about 15 cm below eye level and 23 cm forward at trim. In Hybrid mode the grip height stays fixed until release. In Direct Hands mode the reference is the recentered eye height minus 15.4 cm.
- The display, GPS trail and audio use two 0.65 s filter stages in simulation time. The 20 s average remains separate. Vertical motion and the flight dynamics still use the raw simulation.
- Press O on the keyboard or left X on Quest to show the flight path and airflow. The tapered end trails the particle. Cyan indicates background flow, green lift, gold probable convective lift, blue sink and red a turbulent wake. The gold classification uses a second sample 60 m above the tracer. A strong ridge can also meet this criterion. Start with `-WindSimFlow` to show the overlay immediately.
- Long green and gold ribbons highlight sustained lift. Bright pulses travel along the sampled wind, including horizontal drift. The ribbons show up to 24 seconds of flow in the current field, refreshed every half second. They estimate how the air moves. The glider follows its own trajectory. For a visual check, compare **Matin calme** with **Après-midi thermique** in chase view. Check on Quest that the near fade keeps the view clear.
- The synthetic field combines a continuous source and timed rising parcels spread over five possible sources. Mean wind carries the parcels, which broaden and fade. The simulation samples preregistered terrain and estimates local slope lift. This remains a deterministic training model with prescribed source locations, not a time-resolved CFD weather forecast.
- At 8% simulated deflation a banner shows the affected side and peak percentages until 4 s after the event. Bank above 45 degrees has a separate indication. The logs record event onset. In the default smooth preset turbulence-triggered collapses are disabled.

## Local validation

- Run `scripts/ci.ps1`. The paragliding test sweeps 20–100% inside brake in both directions with 10% outside brake, checks a coordinated left descent and flies two 25 s intervals with the same trim and inside brake in zero wind and in a 4.5 m/s southerly. The synthetic primary has 88 m radius and is positioned for the initial turn at 500 m. With horizontal wind the gains were 41.41 m and 13.70 m and the northward drift was 229.46 m on 2026-12-21. These are isolated model checks. The site terrain, an actual pilot and the light EN-B 24 equipment file are outside this fixture.
- Run `scripts/unreal.ps1 build` then `scripts/unreal.ps1 test`. The stable SSW launch test checks the same wind sample after the glide.
- Clouds are volumetric (P4-A13). Generate their material with `scripts/unreal.ps1 generate-clouds`. Site generation makes it too. Each thermal that carries a cloud has one, at the base the simulation gives it. Distant clouds share the usual base of the day and stay at least 2.5 km from every thermal, so that none promises lift that is not there. Every base is at least 150 m above the ground below it. There is no moisture or condensation model: the base follows the top of the thermals (*estimate*).
- `-WindSimWeather=0..4` picks the sky for a review shot: clear, cumulus, partly cloudy, overcast, mistral. Overcast still has no cloud layer.
- On Quest 3, check that each hand starts at trim on grab, each trigger produces comparable turns, and a sustained turn recovers on release. Check frame timing after the return to deferred rendering. Compare turn and descent rates against pilot tracks before treating the estimates as calibrated.

## Art tools

The local UE 5.8 editor mounts Fab and PCG. Open Fab from the Window menu to browse assets. PCG graphs can distribute meshes on terrain. Check licensing and record sources before adding third-party content. Existing mesh hooks use `/Game/Assets/Foliage/SM_Pine` and `/Game/Assets/Foliage/SM_Oak`.

## Handling, view and landscape update, 2026-12-22

All handling values are *estimates*, not calibrated against pilot tracks.

**Handling.** Holding full inside brake used to dive to 84 degrees nose down, and brake with weight shift went inverted at 362 deg/s. Steering loads now stop growing above 11 m/s, sideslip produces a restoring yaw and side force, and rotation rates are damped. On the light EN-B 24 file, 65% brake gives about 24 deg/s, 100% about 31 deg/s at 25 degrees of bank, and brake with weight shift a spiral of about 38 deg/s. `test_full_control_stays_bounded_and_recovers` holds full control for 20 s on both wings and then releases.

**Left and right.** No sign error was found between the trigger, the C API, the simulation and the meshes. Before this change a trigger alone did not move the visible body at all. A brake or trigger now leans the pilot and canopy toward the same side as the turn. `WindSim.P3.ViewStabilityAndBodyLean` checks this. The headset check below decides whether the reported inversion is gone.

**View.** Frame interpolation now uses the number of ticks really simulated, which removes a judder. In VR the frame time is smoothed, the seat follows the glider heading gradually, and the comfort tunnel follows the rotation of the view.

**Landscape.** The terrain no longer has steps ([ADR-0013](../decisions/0013-rge-alti-native-lattice.md)). The surface scans are 16-bit PNGs that Unreal read as linear, which washed them out. Plants take their colour from the aerial photo and stand on its dark crowns. The photo continues, mirrored, from the site edge to the horizon.

**Foliage and the earlier decision.** The solid placeholder trees stay hidden, as the owner asked in P1. The new leaf-card plants are visible. Start with `-WindSimFlatPhoto` to fly over the bare photo again.

Review options: `-WindSimView=EastM,NorthM,UpM,YawDeg,PitchDeg` fixes the camera and hides the display. `-WindSimExternal` starts in the external camera.

### Quest 3 checklist (owner)

| Check | How | Result |
|---|---|---|
| Left trigger | In flight, pull only the left trigger: the body leans left and the glider turns left | |
| Right trigger | Same on the right | |
| Weight shift | Push the shift control left, then right, without brakes | |
| Full control | Hold full left brake and left shift for 20 s, then release: steep spiral, no tumbling, flies straight again | |
| Comfort | Two 360s each way, then 5 minutes of ridge flight. Note nausea from 0 to 10 | |
| Smoothness | Look at the ground while turning: no double image or stutter | |
| Pilot | Look down at arms, gloves and legs while braking and shifting: hands stay on the toggles, nothing cuts through the view | |
| Landscape | Judge the launch area, the slopes from 50 m, and the horizon | |
| Frame time | `stat unit` over the forest and on the ridge | |

## Steep turns and descent manoeuvres, 2026-12-23

This replaces the turn figures of 22 December above. All values are *estimates* ([ADR-0015](../decisions/0015-coordinated-turns-and-descent-manoeuvres.md)).

**Turns.** The wing banks into the turn: about 45 degrees at full brake. Full brake held for more than one and a half turns leads to a spiral dive, faster with weight shift, described below. In the headset the horizon stays level. Your body, the harness and the wing lean together into the turn ([details](#pilot-bank-ears-by-hand-and-chase-orbit-2026-12-23)).

| Manoeuvre | Keyboard | Gamepad | Quest 3 |
|---|---|---|---|
| Big ears | Page Down: short press keeps them, long press while held | LB, same | Right A, same. Or take the outer front riser on each side with the grips, pull down about 16 cm and hold |
| B-stall | Hold End | Hold RB | Take the risers the same way, with both triggers squeezed before you pull |
| Reserve | Hold Delete for 0.8 s | Hold both stick clicks for 0.8 s | Right hand on the red handle at your right hip, squeeze the grip and pull it well away |

- Release to end the ears or the B-stall. Brakes help the ears reopen. The wing surges forward after a B-stall, so keep height.
- The reserve stays open until you restart the flight from the flight menu.
- These work only in flight. If you still hold the grips from the launch, release them first.

Review options: `-WindSimHold=left,right,shift,ears,bstall,reserve` holds fixed controls, `-WindSimLevelRig` shows the level VR seat on the desktop and `-WindSimLook=yaw,pitch` turns the view.

### Checklist (owner)

| Check | How | Result |
|---|---|---|
| Steep turn | Full right brake for 15 s, then left: the wing stands out on the side of the turn | |
| Feel | Does the turn build and stop like your real wing? Note what differs | |
| Comfort | Note nausea from 0 to 10 after two steep 360s each way | |
| Big ears | Tips fold, sink rises, tips reopen on release | |
| B-stall | At 200 m or more above ground: fast sink, then normal flight on release | |
| Reserve | The hand reaches the red handle. Normal braking never throws it | |
| Accidental grabs | Fly 5 minutes with hands high: no unwanted ears | |
| Link loss | Turn Link off in flight: the PC shows the pause message, and VR returns when Link is back | |

## Spirals, stalls and spins, 2026-12-23

All values are *estimates* ([ADR-0016](../decisions/0016-spiral-stall-and-spin.md)). Start with **En hauteur (+1000 m)** in the menu. The N key cycles through the ground, ridge and high starts. The ridge start is too low for these manoeuvres.

| Manoeuvre | How to enter | What happens | How to stop |
|---|---|---|---|
| Spiral dive | Full brake and full weight shift on the same side, held 6 to 8 s. Since ADR-0017 the brake alone is enough, in about 12 s | Nose down, 10 m/s of sink, up to 3 g | Release both. The wing climbs, then flies level after about 10 s |
| Full stall | Both brakes at full travel, held 3 to 4 s | The wing falls back and folds into a horseshoe, 8 to 9 m/s of sink | Raise both hands. The wing surges forward, then flies |
| Spin | Slow down with both brakes for about 2 s, then release one and keep the other at full travel | The braked half stalls and the glider turns flat at 120 deg/s or more | Raise the brake |

The controls are the usual ones: Q and E with the arrow keys, the gamepad triggers with the left stick, or your hands or triggers with the stick on Quest 3. The display names the manoeuvre. For a stall or a spin it also tells you to raise the brakes.

A full brake from normal speed stays a steep turn, and a short flare does not stall the wing. Both brakes held at full travel for 3 s do, also close to the ground.

Review options: `-WindSimHigh` with `-WindSimAirborne` uses the high start, and `-WindSimThen=seconds,left,right` changes the brakes held by `-WindSimHold` at that simulated time.

### Checklist for spirals, stalls and spins (owner)

A spin turns fast enough to cause nausea in the headset. Try each one on the desktop first, and stop if you feel unwell.

| Check | How | Result |
|---|---|---|
| Spiral | Enter to the right, hold 10 s, release. Repeat to the left. Compare entry, speed and exit with your real wing | |
| Full stall | Hold both brakes, watch the wing, raise both hands | |
| Spin | Enter on each side, then raise the brake | |
| No surprise stall | Thermal and land as usual for 10 minutes: no stall or spin that you did not ask for | |
| Hand travel | On Quest 3, check that your arms reach full brake without strain | |
| Comfort | Note nausea from 0 to 10 after each manoeuvre | |

## Chase view and flight aids, 2026-12-23

The chase view follows the pilot and wing from about 14 m behind, like a drone.

| Action | Keyboard | Gamepad | Quest 3 |
|---|---|---|---|
| Pilot view / chase view | X or F2 | Y | Click the right stick |
| Show or hide the flight path and aerology together | O | Menu | Left X |
| Aerology alone | Y | Menu | Menu |
| Turn around the glider in the chase view | Mouse | Right stick | Right stick. Turn your head to look around |
| Return behind the glider | V | | Left Y (recenters the headset) |

- The view trails behind in turns. In a spin or a fast spiral it stops turning and watches from one side.
- It climbs over the terrain at launch. It does not avoid trees.
- In the headset the horizon stays level. The brakes, risers and reserve work with the same hand movements as in the pilot view, although you do not see your hands next to you.
- The quality profile is now on the P key only. It was on the right stick click.

`-WindSimExternal` starts in the chase view.

### Checklist for the chase view (owner)

| Check | How | Result |
|---|---|---|
| Switch | Click the right stick in flight, twice: clean cut each way | |
| Framing | Pilot and whole wing visible in level flight and in a steep turn | |
| Controls | In the chase view, brake and turn each way with your usual hand mode | |
| Menu | Open the menu in the chase view: it appears in front of you and is readable | |
| Launch | Start on the ground in the chase view: no terrain in front of the camera | |
| Comfort | Note nausea from 0 to 10 after 5 minutes with turns | |
| Flight aids | Left X shows, then hides, the path and the aerology together | |

## Flight menu in the headset, 2026-12-23

Right B no longer restarts the flight. It pauses the flight and opens the menu, like the left Menu button. Right A no longer changes the wind in flight. It selects in the menu, and holds the big ears in flight.

| Menu row | Effect |
|---|---|
| Reprendre le vol | Resumes the flight. B does the same |
| Retourner au decollage | Restarts from the take-off |
| Menu du site | Start, guide, route, air and controllers. *Reprendre le vol en pause* returns to the flight |
| Menu principal | Map, pilot, wing and harness. B goes back step by step to the paused flight |
| Settings | Weather, vario zoom, flight aids, VR brakes, view and sound. Wind, start, wing, pilot and harness moved to the two menus above |
| Quitter le jeu | Closes the program |

- In flight, the take-off and replay rows end the flight, so they ask for a second press. Quit always asks. Move to another row or press B to cancel.
- A brake trigger or stick still held when the menu opens does nothing until you release it.
- After a landing, the menu opens on **Retourner au decollage** and one press restarts.
- On the keyboard, R still restarts. Esc goes back in the menus and quits at once in flight.

### Checklist for the flight menu (owner)

| Check | How | Result |
|---|---|---|
| Open and resume | Press B in flight, then B again: the flight continues where it was | |
| Held controls | Press B while braking and shifting weight: the menu opens and nothing is selected | |
| Take-off | Choose the take-off row: it asks first, then restarts on the second press | |
| Main menu | Open it from a flight, then press B: the same flight resumes | |
| Quit | Choose quit and confirm: the program closes | |
| Reading | All rows are readable in the headset | |

## Canopy shape, 2026-12-23

The wing is drawn with its real thickness: a full airfoil section, ballooned cells and open air intakes with the ribs visible inside. This is visual only. The flight model and the replay hashes do not use it.

| Part | Value for the light EN-B 24 | Source |
|---|---|---|
| Projected span, root chord, cells | 9.22 m, 2.56 m, 55 | Published technical table, already in the wing sheet |
| Section | NACA 24018: 18 % thick, 2.1 % camber | *Estimate*. Section used for a wing model in [glidersim](https://github.com/pfheatwole/glidersim) |
| Planform | Elliptical chord, sections aligned at 70 % chord | *Estimate*, same model |
| Arc | Ellipse, 32 deg mean and 75 deg tip anhedral | *Estimate*, same model |
| Tip washin | 4 deg | *Estimate*, same model |
| A and C line tabs | 11 % and 59 % chord | *Estimate*, line plan of the same model, as quoted in glidersim |
| B line tabs, air intakes, sharknose, ballooning | 34 % chord, 2.5 to 7.5 % chord, 1 % chord, 4.4 cm | *Estimate*, no published value found |

Check: this shape unrolls to a flat span of 11.65 m and a flat area of 24.1 m2. The published table gives 11.44 m and 23.8 m2. The test `WindSim.P3.CanopyShape` keeps both within 3 %. It also checks the thickness, the open intakes and the direction of the surfaces.

The values are in the `visual.geometry` block of each wing sheet. The parameters come from glidersim (MIT licence); no code was copied.

Review shots on the desktop, for example the leading edge from the front:

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\unreal\WindSimUE\WindSimUE.uproject" -game -nohmd -RenderOffscreen -ResX=1600 -ResY=900 -nosound -unattended -WindSimExternal -WindSimAirborne -WindSimHigh "-WindSimLook=170,12" -WindSimChaseM=4 -WindSimFocusUpM=6.5 "-WindSimShot=$env:TEMP\wing.png"
```

`-WindSimChaseM` sets the camera distance, `-WindSimFocusUpM` the height it looks at above the pilot, and `-WindSimShotAt` the delay in seconds before the picture.

### Checklist for the canopy (owner)

| Check | How | Result |
|---|---|---|
| Pilot view | Look up in flight: thick wing, cells and intakes look right | |
| Manoeuvres | Brakes, big ears, B-stall and full stall: no torn or crossing cloth | |
| Headset | Frame rate stays steady in turns, no shimmer on the seams | |

## Pilot bank, ears by hand and chase orbit, 2026-12-23

**Pilot and harness.** In the headset the wing banked but the pilot and harness stayed flat. Now only the view stays level. The body, harness, instruments, risers and wing turn together about your eyes with the simulated bank and pitch, so the lines run straight from the wing to the harness. This is visual only.

- The vario, the brake loops and the red handle lean with the seat in a turn. Take them where you see them.
- The reserve also accepts your hand at your own right hip, where the reflex goes.

**Big ears.** Three ways in the headset:

| Way | How |
|---|---|
| Button | Hold right A. Release to reopen |
| On the risers | Put a hand on the outer front riser, squeeze the grip, then do the same on the other side. Pull both down about 16 cm and hold |
| Without aiming | Both hands above your eyes, squeeze both grips together, pull down |

- A short pulse confirms each riser. That hand no longer brakes until you let go.
- Both tips fold together. Pulling one side alone does nothing, because the flight model has no single ear yet.
- With a button, the pilot's hands go up to the risers in the chase view.

**Chase view.** The right stick turns around the glider: left and right for the side, up and down for the height, from 55 degrees above to 30 degrees below. The horizon stays level. Weight shift and speed bar are on the left stick only in this view. Left Y, or switching the view, returns behind the glider.

### Checklist for bank, ears and orbit (owner)

| Check | How | Result |
|---|---|---|
| Pilot view | Full brake for 15 s each way, look down: legs, harness and vario lean with the wing | |
| Chase view | Same turn from the drone: pilot in line with the lines | |
| Hands | In a steep turn, let go of the brake loops and take them again | |
| Ears, button | Hold right A, release | |
| Ears, risers | Take one side, then the other, pull, release. Are the risers within reach? | |
| Orbit | See the glider from both sides, the front, above and below | |
| Comfort | Note nausea from 0 to 10 after steep turns in the pilot view, then after 2 minutes of orbit | |

## Landing, thermals, lee side, 360s and crash, 2026-12-23

All figures are *estimates*. Decisions, measurements and changed tests: [ADR-0017](../decisions/0017-surface-layer-columns-rotors-and-flight-end.md).

**Final glide.** The wind now fades towards the ground and flat fields give no lift. The default wing sinks about 1.0 to 1.2 m/s on final, against 0.8 before.

**Landing.** Keep running after contact. The wing stays up while you run and goes down behind when you stop or brake fully. The result, flight time and impact are then shown, and the menu opens after 4 s with the take-off row selected.

**Crash.** Hitting the ground too hard, too fast, in a steep bank, on a steep slope or with a wing tip ends the flight. The pilot falls over, the wing collapses, and the message gives the cause.

**Engaged 360s.** Hold one brake fully down for about 12 s. The wing sinks 8 to 10 m/s. Weight shift on the same side makes it about 11 m/s. Release to exit.

**Aerology display** (X in the headset shows it with the path, `Y` on the desktop):

| Drawing | Meaning |
|---|---|
| Golden columns with rising rings | Thermals. They widen upwards and lean with the wind |
| Green ribbons | Lift along a slope |
| Turning red coils | Turbulent rollers behind the relief. Danger: they fold the wing, even with turbulence off |

**Big ears.** The tips now fold completely under the wing.

Review shots can start from any scenario with `-WindSimScenario=FilePath`. `-WindSimShotHud` keeps the display in the picture.

### Checklist for landing, air and crash (owner)

| Check | How | Result |
|---|---|---|
| Final | Land into wind at 15 and 25 km/h: is the sink right, above all in the last 20 m? | |
| Landing run | Land with and without a flare. Watch the wing go down in both views | |
| Crash | Fly into the hillside, then land in a turn: the flight ends with the right cause | |
| Crash, comfort | In the headset, the view drops about 0.8 m in 1.6 s. Note nausea from 0 to 10 | |
| 360s | Start **En hauteur**, hold one full brake 20 s, release. Judge entry, sink and exit | |
| Thermals | Circle in a golden column. Are the width, lean and strength right? | |
| Lee side | Fly behind the ridge at 25 km/h of wind. Is it too weak or too strong? | |
| Big ears | Look at the tips from the pilot view and from the drone | |
| Launch | Take off at 0, 5 and 15 km/h of wind | |
| Frame rate | Flight aids on, in the headset, near columns and rollers | |

## Harness, handles and gloves, 2026-12-23

The harness is now one sewn shell with padding, seams, a zip, a carbon footplate and rounded instruments. The carabiners sit at chest height and a strap leads up to the risers, which have not moved. The brake handles are a padded grip in a webbing loop. The gloves and forearms have panels and cuffs. Dark colours were shown as pale blue before; they now match the equipment sheets.

New checkouts need new materials: run `Scripts/generate_equipment_materials.py` in the editor and `./scripts/unreal.ps1 generate-pilot`.

`-WindSimHarness=open-progression` picks a harness for review shots.

**Landing message.** A landing that is hard only because of the speed over the ground (above 27 km/h) now says **ATTERRISSAGE TROP RAPIDE**. The message also gives the speed over the ground.

Moving the harness costs 0.9 ms of CPU time per change of weight shift, and 3.2 ms per change of posture near the ground (Ryzen 9 9950X, desktop).

### Checklist for harness and handles (owner)

| Check | How | Result |
|---|---|---|
| Harness, headset | Look down and to both sides. Are the shapes and sizes believable? | |
| Handles | Take both brakes. Does the grip sit in the closed hand? | |
| Straps | In turns, does a strap or carabiner disturb the view? | |
| Weave | Does the cloth shimmer in the headset? | |
| Frame rate | Shift weight from side to side in flight | |

## Risers, 2026-12-23

Four slim straps now run from the carabiner to the lines on each side: two red front straps (the outer one is for big ears), then B and C in dark cloth. They have sewn ends and steel maillons with rubber inserts. The speed line runs over two pulleys on the front strap. The C strap has a rear steering handle, the brake pulley and a magnet for the brake handle.

These details are visual only. You take the outer front riser at the same place as before, and the rear handle and the magnet cannot be used.

Lines, handles and risers together cost 0.6 to 0.7 ms of CPU time per update, and up to 1.6 ms when the straps move (Ryzen 9 9950X, desktop). Before, it was 0.5 ms.

### Checklist for risers (owner)

| Check | How | Result |
|---|---|---|
| Look, headset | Look up along both risers. Are the size, spacing and details believable? | |
| Big ears | Take the outer front riser on each side. Is your hand on the strap? | |
| View | In turns and with weight shift, do the straps disturb the view? | |

## Thermals, routes and effects, 2026-12-24

### Thermal modes

Choose **Mode des thermiques** on the start page or the aerology page.

| Mode | What happens |
|---|---|
| Libre | The generic day used so far. The other settings decide |
| Stable | The main thermals of the site, always on, in light smooth air. For learning the site and its routes |
| Vivant | Thermals last about 5 to 15 minutes, then fade. Moderate gusts and turbulence |
| Engage | Short lives, quiet spells, some thermals without a cloud, rotors and wind shifts |
| Aleatoire | Drawn for the day number, month, hour and wind |

- Choosing a mode sets a suitable strength. **Intensite de l'air** changes it afterwards.
- **Jour** is a number from 1 to 999. The same number and settings give the same air.
- In these modes each cumulus belongs to one thermal and lags it slightly. A shrinking cloud means the lift below is ending.
- The aerology page has a switch for thermals, gusts, turbulence and rotors.
- **Ascendance de pente** is *Facile* or *Realiste* ([ADR-0034](../decisions/0034-easy-or-realistic-slope-lift.md)). The routes are rated for *Facile*. With *Realiste*, reaching a turnpoint can take extra climbs.
- The windsocks at launch and landing follow the simulated wind.

Thermal places and strengths are *estimates* from the terrain. No flight confirms them.

### Routes

Choose **Parcours** on the start page or the aerology page. La Romanière has three:

| Level | Distance | Climbs needed |
|---|---|---|
| 1 | 0.7 km | 0 |
| 2 | 2.7 km | 1 |
| 3 | 5.7 km | 2 |
| 3 · Le tour des Opies | 5.3 km | 2 |

The climb counts are estimates. The autopilot used three on the Opies circuit with realistic slope lift. For a separate ridge test, try 18 km/h from 195° and normal turbulence. From launch, turn right along the west shoulder and work the rock band before heading north to the summit. Follow the ridge west, push out over the plain, then regain the ridge to return.

- Yellow marks the next cylinder, green the goal and blue the others. A passed cylinder disappears.
- The clock starts when you leave the start cylinder, or fly into it.
- The vario shows the next turnpoint, its bearing and distance, the glide you need and the time.
- At the goal you see your time and your best time for the same route, day, start and wing. Results stay on this PC in `Saved/WindSim/route-results.jsonl`.
- Changing the air on the way makes the flight unranked.
- Start with **Stable**, the mode the routes were rated in.

Airspace is not modelled. A route is not advice for real flying.

For a quick start from the command line: `-WindSimMode=1..4 -WindSimDay=<n> -WindSimRoute=1..4`.

### Checklist for thermals, routes and effects (owner)

The owner validated the flight on 2026-12-24, without a result per line. The lines below stay open for details and for the local pilot.

| Check | How | Result |
|---|---|---|
| Finish a route | Stable, level 1, then level 2. Did you reach the goal and see your time? | |
| Lift, with a local pilot | Are the thermals where you expect them? Too strong, too weak? | |
| Levels, with a local pilot | Do the levels match the effort? | |
| Modes | Are Vivant and Engage clearly different, and still flyable? | |
| Clouds | Vivant: does a cloud grow and fade in a believable way? | |
| Windsocks | Change the wind force and direction. Do both follow? | |
| Switches | Turn each effect off in flight. Does the air change as expected? | |
| Cylinders, headset | Are they readable without disturbing the view? | |
| Menus, headset | Both pages have more and smaller rows. Can you read and select them? | |
| Vario, headset | Can you read the route lines at the normal zoom? | |
| Frame rate, headset | Vivant with a route and clouds in view | |

## Planfait and the tour of Lake Annecy, 2026-12-24

Choose **Site** on the start page. The other level opens and keeps your harness, pilot and headset settings. The game still starts at La Romanière.

- **Decollage** chooses Planfait, Forclaz, Semnoz or Entrevernes. Entrevernes faces east and gets an east wind.
- **Aerology display** (Y) also shows where to go: blue signs for launches and green signs for landings, with the distance. The sign of the nearest landing is larger. On the ground, arrows show the launch run and rings show the landing.
- **Parcours** has five routes. Two go around the lake.

| Route | Distance | Climbs needed | Autopilot time |
|---|---|---|---|
| Petit tour du lac | 21 km | 6 | 1 h 59 |
| Grand tour du lac | 33 km | 8 | 3 h 19 |

- Start with **Stable**. Leave each thermal high: at least up to the ridge before crossing the lake.
- The vario has a 12 km zoom that shows the whole lake. It points to the nearest landing.
- **Libre** is not offered here. Its thermals are placed for La Romanière.
- The trees near you are loaded as you fly. The rest of the forest is in the photo.

Thermals are *estimates* from the terrain, and the wind does not bend around the mountains yet. Airspace is not modelled: in reality the Annecy control zone and the nature reserves restrict these flights.

From the command line: `/Game/Maps/Site_annecy-planfait -WindSimLaunch=1..4 -WindSimRoute=1..5`.

### Checklist for Planfait and the lake (owner)

| Check | How | Result |
|---|---|---|
| Change site | Go to Planfait and back to La Romanière from the start page | |
| Planfait to Perroix | Launch, fly to the landing, land by the T | |
| Launch place, with a local pilot | Is the launch at the right place, height and slope? | |
| Other launches | Take off from Forclaz, Semnoz and Entrevernes | |
| Relief | Do you recognise the Dents de Lanfon, the Tournette, the Taillefer and the Semnoz? | |
| Trees | Do beech and spruce look right, and do they appear without distracting you? | |
| Lake | Does the water look right, near and far? | |
| Tour of the lake | Stable, Petit tour du lac. Did you finish it? | |
| Thermals, with a local pilot | Are they where you expect them? Too strong, too weak? | |
| Frame rate, desktop and headset | Low over the forest at Talloires, then high over the lake | |

## Moustiers, Aiguines and the Verdon, 2026-12-24

Two new entries under **Site** on the start page. Each has full detail around its own launches. Both contain every launch and landing below, so you can fly from one to the other.

| Site | Full detail around | Decollage 1 | 2 | 3 | 4 |
|---|---|---|---|---|---|
| Moustiers | The bowl, the village, Montdenier, Courchon | Montdenier | Courchon | Les Vernis | Le Puits |
| Aiguines | Les Vernis, Le Puits, Galetas, the entrance of the gorge | Les Vernis | Le Puits | Montdenier | Courchon |

Landings: Reine Jeanne and Vincel at Moustiers, Galetas on the lake shore.

**Les Vernis and Galetas (P4-A15).** Les Vernis stands on the crest between the lake and the Verdon. Just above it you see the river on the other side. To land, follow the crest north to the lake. The bridge, Pont du Galetas, marks the entrance of the gorge. The landing is on the beach 600 m south-west of it, with the campsite behind. Le Puits is a separate launch 1.2 km further south, on a west slope without that view.

| Route | From | Distance | Climbs needed | Autopilot time |
|---|---|---|---|---|
| Tour du bocal de Moustiers | Montdenier | 8.5 km | 1 | 51 min |
| De Moustiers aux gorges | Montdenier | 8.4 km | 2 | 51 min |
| Les cretes du Chiran | Montdenier | 13.6 km | 3 | 1 h 24 |
| L'entree des gorges | Les Vernis | 4.8 km | 1 | 34 min |
| Le grand canyon | Les Vernis | 12.7 km | 3 | 1 h 15 |
| D'Aiguines a Moustiers | Les Vernis | 8.1 km | 1 | 42 min |

- The routes found by the program come first in the list: three at each site.
- Over the gorge, stay high. There is no landing at the bottom.
- Thermals, plant species and launch positions are *estimates*. The wind does not bend around the cliffs yet.

**These routes are not advice for real flying.** Airspace, the nature reserve, protected birds and local site rules of the Verdon are not modelled and were not checked.

From the command line: `/Game/Maps/Site_moustiers-verdon` or `/Game/Maps/Site_aiguines-verdon`, with `-WindSimLaunch=1..4` and `-WindSimRoute=` 1 to 6.

### Checklist for the Verdon (owner)

| Check | How | Result |
|---|---|---|
| Launches | Take off from Montdenier, Courchon, Le Puits and Les Vernis. Right place, slope and direction? | |
| Landings | Land at Reine Jeanne, Vincel and Galetas | |
| Bowl | Fly the tour of the bowl. Do you recognise the village, the cliffs and the chapel gully? | |
| Gorge | Fly from Les Vernis to the entrance of the gorge. Does the light look right in the shade? | |
| Arrival at Galetas | From Les Vernis, do you recognise the bridge, the beach and the campsite? | |
| Plants | Oak, pine and heath: right places, right density? | |
| Lake | Water level and shore, near Galetas and from high up | |
| Thermals, with a local pilot | Are they where you expect them? | |
| Frame rate, desktop and headset | Low over the forest at Aiguines, then in the gorge | |

## Windsocks and wind sound, 2026-12-24

**Windsocks.** A steel mast with guy lines carries a hoop that swivels into the wind. The sock hangs limp in calm air, fills from the mouth and is level at about 15 knots. It lags and flutters in gusts. This is visual only.

| Wind at the mast | What you see (*estimate*) |
|---|---|
| 1 m/s | Hangs almost straight down, flat and folded |
| 3.5 m/s | About halfway up |
| 8 m/s and more | Level and full, fluttering at the end |

**Wind sound.** It is now in stereo and follows the air, not the ground speed. All levels are *estimates*; no recording was used.

- Brake and it gets quieter. Use the speed bar or enter a spiral and it gets louder and higher.
- Turn your head and the ear facing the wind hears more. In the headset this follows your real head.
- An open wing makes no sound of its own, also in rough air: you hear the airspeed change. A collapse, a stall or a B-stall adds a soft, dull rustle above you. The first version clapped; the owner rejected it on 2026-12-24.
- On the ground you hear the wind of the place. Menus are silent.
- **M** still mutes the wind and the vario together.

To export the test sounds as raw 48 kHz stereo floats, run the test `WindSim.P4.WindSound` with `-WindSimSoundDump=<folder>`.

### Checklist for windsocks and wind sound (owner)

| Check | How | Result |
|---|---|---|
| Windsocks | Set the wind to 5, 15 and 30 km/h. Does the sock look right each time? | |
| Speed by ear | Brake, then full bar. Can you hear your speed without the vario? | |
| Balance | Is the vario clear over the wind in normal flight and in a spiral? | |
| Head, headset | Look left and right in flight. Does the louder ear feel natural? | |
| Rough air | Turbulence, then a collapse. Does the wing sound right now? | |
| Clean sound | No clicks or dropouts, also in the headset | |

## Start page, saved choices and rotors, 2026-12-24

> Changed on 2026-12-27: see [Main menu, page of the site and descent on ears](#main-menu-page-of-the-site-and-descent-on-ears-2026-12-27).

**Start page.** The game opens in full screen over a relief map of the south-east of France. Click a site and a launch on the left, or change the rows on the right, then press Enter. The level of another site loads at that moment. In the headset the map lies in front of you like a table top.

**Saved choices.** Site, launch, wing, harness, pilot, air, controls and sound come back at the next start. Set *Au prochain demarrage* to go straight to the saved launch. **R** on the start page gives the default values. The file is `Saved/WindSim/settings.json` beside the game.

**Rotors.** The air now rolls behind small crests too, such as the one behind the launch of La Romanière. All figures are *estimates* ([ADR-0024](../decisions/0024-rotors-behind-small-relief-and-danger-display.md)).

| Wind | What happens there |
|---|---|
| 9 km/h | Nothing |
| 16 km/h | Partial collapses, rarely severe |
| 23 km/h and more | Severe collapses, also with active brakes |

With the air shown, red coils show the rollers ([ADR-0033](../decisions/0033-wakes-of-mountains-and-guidance-apart-from-the-air.md)). The moving map shades the lee zones red, a banner warns up to 10 s ahead, and the edge of the screen glows. *Alerte rouleaux* turns this off. A real pilot sees none of it.

### Checklist for the start page and rotors (owner)

| Check | How | Result |
|---|---|---|
| Full screen | Start the game. Does it fill the screen, sharp, on the right monitor? F switches | |
| Map | Choose each site. Do the pins stand in the right places? | |
| Saved choices | Choose Annecy, Forclaz and a wind, quit, start again | |
| Direct start | Set *Au prochain demarrage*, quit, start again. Are you on the launch? | |
| Rotors | La Romanière, 16 then 23 km/h from the south. Fly behind the crest. As on the real site? | |
| In front | Same wind, stay in front of the crest. Is the air still clean? | |
| Danger display | Is it clear without hiding the view? Is the alert early enough to turn away? | |
| Map, headset | Is the table top at a comfortable place and size? | |
| Alert, headset | Can you read the strip without it being in the way? | |
| Link card | Run `scripts/link-card.ps1`, restart Link, open the app list. Name and picture? | |

## Guided flight, replay, opinion and breeze, 2026-12-26

**Vol guide, pas a pas** (start page) shows one instruction at a time, from inflation to landing. It is on for a new install and off if you already had saved choices. It never touches the controls. Its arrows and signs show without the aerology. From Forclaz and the Semnoz it warns that the landing is out of reach by a glide.

**Revoir le dernier vol** (flight menu) flies the last flight of this site again from its controls, and compares the state every second. The banner tells whether both flights are identical.

**Donner mon avis** (flight menu) asks seven short questions and saves them with the trace in `Saved/WindSim/feedback`. Nothing is sent.

**Effet : brises du lac et des pentes** (air settings, Annecy only) adds the breeze of the lake and the wind up sunny slopes ([ADR-0026](../decisions/0026-lake-and-slope-breeze.md)). Off by default. With the wind library, the ridge wind of Annecy now bends around the relief within 2.4 km of Planfait. All values are *estimates*.

| Command line | Does |
|---|---|
| `-WindSimTrace=<folder>` | Writes the traces there |
| `-WindSimReplay=<file>` | Flies a trace again, for example one from a tester |
| `windsim-cli trace --file <file>` | The same check without Unreal |

### Checklist for the air of every site and the guidance (owner)

| Check | How | Result |
|---|---|---|
| Guidance alone | Planfait, *Vol guide* on, air off. Do the arrows and signs tell you where to go at all times? | |
| Both together | Same flight, press Y (left X in VR). Can you still tell the way from the wind? | |
| Route | Guide off, choose a route. Is the next beacon clear? | |
| Headset | Are the signs and arrows readable, without hiding the view? | |
| Lee sides | Each site, 20 to 30 km/h, fly behind the main relief. Are the rotors where you expect them? | |
| Slope lift | Soar the main slope of each site with *Ascendance de pente* on *Facile*, then on *Realiste*, in the same wind. Which one is closest to the real site? Is *Facile* easy enough? | |

### Checklist for the guided flight and the alpha package (owner)

| Check | How | Result |
|---|---|---|
| Guide, desktop | Planfait, *Vol guide* on. Follow only the words. Do you land at Perroix? | |
| Guide, headset | Same flight. Can you read the strip without it being in the way? | |
| Words | Is each instruction clear and in time? | |
| Replay | *Revoir le dernier vol*, on the desktop and in the headset. Comfortable to watch? | |
| Opinion | Fill it in on the desktop and in the headset | |
| Breeze | Planfait, *brises du lac et des pentes* on. Believable to you and to a local pilot? | |
| Standalone package | Copy `build\standalone\Windows` to a PC without the repository and follow `LISEZ-MOI.txt` with the network off | |
| New wing | Does the generic wing in the package look right? | |

## Main menu, page of the site and descent on ears, 2026-12-27

**Main menu.** The game opens on the map with every site. Choose the pilot, the wing and the harness on the right. Click a site to see its launches, then click a launch.

**Page of the site.** Start, guided flight, route, wind, hour and sky, with the launch behind it and the wind drawn on a compass. **Aller au decollage** starts the flight. Esc or B goes back to the main menu.

**Controllers.** *Voir les manettes et le clavier*, on both pages and in the flight menu, shows each button of the Quest 3, the gamepad or the keyboard with its action. Left and right change the device.

**In the headset** point the right controller at a row or at a pin on the map and pull the trigger. The stick and A also work.

**Descent on big ears** ([ADR-0028](../decisions/0028-map-first-menus-and-latched-ears.md)):

| Step | Quest 3 | Gamepad | Keyboard |
|---|---|---|---|
| Fold the ears | Short press on right A | Short press on LB | Short press on Page Down |
| Add the speed bar | Either stick forward | Left stick forward | Space |
| Steer with the harness | Same stick to the side | Same stick to the side | Left and right arrows |
| Open the ears | Press again | Press again | Press again |

A longer press folds the ears only while you hold it. The speed bar and the harness go together in the corner of the stick. In the headset, *Se pencher* on the page of the site also lets you lean with your body. It is off by default.

### Checklist for the menus and the descent on ears (owner)

| Check | How | Result |
|---|---|---|
| First start, desktop | Give the mouse to someone who does not know the game. Do they reach the take-off alone? | |
| Language | Change *Langue / Language* in the main menu, then fly. Is every text in the right language, and does it fit? | |
| Way back | From the page of the site, change the site, then the wing. Clear? | |
| Map, headset | Do all the sites show below the menu, Annecy included? Is the menu too high for the neck? | |
| Site settings | Click a site, change the wind beside the map, take off. Clear? | |
| 3D models | Turn the wing, the pilot and the controllers, with the mouse and with the trigger. Do the labels point at the right buttons of your controllers? | |
| Paused flight | In flight, open the menu, the page of the site, then resume | |
| Controllers page | Does each button do what the picture says, on Quest 3 and gamepad? | |
| Pointer, headset | Is the beam on the controller, does it hit the row you aim at, and the pins? | |
| Reading, headset | Is every page sharp and at a comfortable place? | |
| Ears, bar, harness | Short press on A, stick forward, then to the corner. Do all three hold together? | |
| Opening | Press A again. Do the ears open at once, and never by surprise? | |
| Lean, headset | *Se pencher* on the body, Y to recentre, then lean on ears. Natural and comfortable? | |
| Sink | Is the descent on ears with the bar as fast as on a real wing? | |

## Take-off and handling on the ground, 2026-12-30

Everything here is an *estimate* ([ADR-0037](../decisions/0037-take-off-as-a-swinging-wing.md)). The flight itself did not change.

- The wing swings up over the pilot, faster with more air, and overshoots. Brakes check it. Unchecked in strong wind it folds.
- It comes down without wind or speed. Before, it stayed up for ever.
- The feet leave the ground when the wing carries the weight, without a jump in speed. They can touch again in the first metres: keep running.
- A take-off without wind is possible. Before, it was not.
- You can turn under the wing and raise it facing it. The wing stays where it is, and the lines cross.
- The run held over the lift-off is not the speed bar until you release it.
- In the headset, leaning the body no longer turns you on the ground. It is on by default since 2026-12-30.

### Checklist for the take-off (owner)

| Check | How | Result |
|---|---|---|
| No wind | Wind at 0, hold I and Space. Is the length of the run right? | |
| 10 km/h | Raise, check with the brakes, run. Natural? | |
| 25 km/h | Raise without brakes: the wing folds. With brakes: it stays | |
| Overshoot | Is its speed right, and is the time left to brake enough? | |
| Feet touch again | Release the run early at 10 km/h. Do the feet land and run on without a jolt? | |
| Facing the wing | Turn round, raise, turn back, run. Does the drawn wing stay in place? | |
| Lift-off | Is the change from the ground to the flight smooth, picture included? | |
| Headset | Same checks with the grips and the stick. Look around and lean on the ground: you must not turn | |
| Comfort, headset | Any discomfort in the run or at the lift-off? | |
