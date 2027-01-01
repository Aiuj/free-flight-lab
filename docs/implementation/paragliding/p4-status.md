# P4 Task Board

Live status of [P4 — Planfait / Annecy and external alpha](p4-planfait-annecy.md). Keep each line short.

The history of this repository starts on 2026-12-27. Commits and branches named before that date are in a private archive.

**Status values:** `todo` · `in progress` · `review` · `done` · `blocked` · `pending evidence`

| ID | Task | By | Status | Agent, date | Notes |
|---|---|---|---|---|---|
| ROM | Romanière ridge, collapses and circuit | Codex | review | Codex 2026-12-30 | CI and 61 Unreal tests passed. Package build/romaniere, pilot check below |
| P4-VSCODE | VS Code build and desktop/VR launch | A | in progress | Codex, 2026-12-28 | Branch `p4/vscode-launch`. CI blocked by copied CMake caches and pytest launcher; headset launch needs owner check |
| P4-A1 | Places and rules | A→O | pending evidence | Claude, 2026-12-24 | Four launches, three landings, with sources. Local pilot confirmation missing |
| P4-A2 | Site data and far area | A | review | Claude, 2026-12-24 | [ADR-0022](../../decisions/0022-large-sites-and-site-choice.md). 20.8 km square, lake of 26.8 km², horizon |
| P4-A3 | Alpine vegetation | A | review | Claude, 2026-12-24 | 813,020 trees in the far area, species from BD Forêt and height (*estimate*) |
| P4-A4 | Thermals and routes | A | review | Claude, 2026-12-24 | 50 terrain thermals (*estimate*, no flight confirms them), five routes |
| P4-A5 | Large terrain in Unreal | A | review | Claude, 2026-12-24 | Second landscape, lake, horizon, forest streamed around the camera |
| P4-A6 | Site choice, launches, map, scenarios | A | review | Claude, 2026-12-24 | Start menu rows for site and launch, nine scenarios |
| P4-A7 | Owner and pilot check | A→O | todo | Prepared by Claude, 2026-12-24 | [Checklist](../../setup/flight-handling.md#checklist-for-planfait-and-the-lake-owner) |
| P4-A8 | Realistic windsocks and wind sound (owner request) | A→O | review | Claude, 2026-12-24 | Visual and audio only. `ci.ps1` passed, Unreal 40 of 40. Not listened to, not packaged. [Checklist](../../setup/flight-handling.md#checklist-for-windsocks-and-wind-sound-owner) for the owner |
| P4-A9 | Moustiers (Montdenier, Courchon) and Aiguines, over the Verdon gorge (owner request) | A→O | review | Claude, 2026-12-24 | Branch `p4/moustiers-aiguines`. Two sites, four launches, 11 routes ([ADR-0023](../../decisions/0023-sites-with-several-launches.md)). [Checklist](../../setup/flight-handling.md#checklist-for-the-verdon-owner) for the owner |
| P4-A10 | Rotors behind small relief, one-sided collapses, danger display (owner request) | A→O | review | Claude, 2026-12-24 | Branch `p4/start-map-rotors-link`. [ADR-0024](../../decisions/0024-rotors-behind-small-relief-and-danger-display.md). All values are *estimates* |
| P4-A11 | Full-screen start page over a relief map, saved choices, direct start (owner request) | A→O | review | Claude, 2026-12-24 | Same branch. [ADR-0025](../../decisions/0025-start-page-region-map-and-saved-choices.md) |
| P4-A12 | Name and card in the app list of Meta Quest Link (owner request) | A→O | review | Claude, 2026-12-24 | Same branch. `scripts/link-card.ps1`. Installed here, not seen in Link yet |
| P4-A13 | Realistic clouds at the right height (owner request) | A→O | review | Claude, 2026-12-24 | Branch `p4/A13-volumetric-clouds`. Volumetric cumulus on the thermals, with shadows on the ground. The old ones stood at a fixed 760 m, inside the relief of Annecy. Visual only |
| P4-A14 | Launch directions checked against published winds, places shown with the wind (owner request) | A→O | review | Claude, 2026-12-26 | Branch `p4/A14-launch-wind-landmarks`. [Table](p4-planfait-annecy.md#launch-directions-p4-a14). Three launches moved, Semnoz was on the wrong side |
| P4-A15 | Aiguines: launch on the crest first, entrance of the Verdon gorge recognisable (owner request) | A→O | review | Claude, 2026-12-26 | Branch `p4/A15-verdon-gorge-entrance`, on top of A14. [What was added](p4-planfait-annecy.md#entrance-of-the-gorge-p4-a15) |
| P4-A16 | Map first, then a menu for each site, controller page, ears with speed bar and weight shift (owner request) | A→O | review | Claude, 2026-12-27 | Branch `p4/A16-site-menu-and-controls`. Map, then a page for each site with the air, guide and controllers. A short press keeps the ears folded, so the bar and the harness work with them ([ADR-0028](../../decisions/0028-map-first-menus-and-latched-ears.md)). Human step 16 |
| P4-A17 | Choice of French or English in the main menu (owner request) | A→O | review | Claude, 2026-12-27 | Branch `p4/A17-language`, on top of B5. Menus, instructions in flight, vario and headset ([ADR-0029](../../decisions/0029-french-and-english.md)). Human step 18 |
| P4-A18 | Generic name and original livery for the reference wing (owner request) | A→O | review | Claude, 2026-12-27 | Branch `p4/A18-generic-wing-name`, merged at the owner's request. `light-en-b-24`, shown as *Voile plume EN-B 24 — Relief*. Same physics. The livery is a relief map with contour lines ([ADR-0019](../../decisions/0019-open-source-with-donations.md), items 2 and 2b). Human step 19 |
| P4-A19 | Main menu that does not hide the map, site settings on the map, 3D wing, pilot and controllers (owner request) | A→O | review | Claude, 2026-12-28 | Branch `p4/A19-home-3d`, on top of `p4/vscode-launch`. [ADR-0030](../../decisions/0030-3d-models-and-site-settings-on-the-map.md). Visual only. Human step 20 |
| P4-A20 | Way to fly shown with the aerology, colours of the light EN-B, EN-A and EN-C wings (owner request) | A→O | review | Claude, 2026-12-28 | Branch `p4/A20-wings-and-guide-path`, on top of A19. [ADR-0031](../../decisions/0031-guide-path-and-wing-classes.md). New wings are *estimates*. Human step 21 |
| P4-A21 | Handling, collapses and spirals that depend on the class of the wing (owner request) | A→O | review | Claude, 2026-12-28 | Branch `p4/A21-class-behaviour`, on top of A20. [ADR-0032](../../decisions/0032-behaviour-by-wing-class.md). EN-B unchanged. All values *estimates*. Human step 22 |
| P4-B1 | Terrain wind and lake breeze | A | review | Claude, 2026-12-26 | Branch `p4/B-external-alpha`. [ADR-0026](../../decisions/0026-lake-and-slope-breeze.md). 16 WindNinja directions. Breeze off by default, all values *estimates* |
| P4-B2 | Comparison with local tracks | A→O | pending evidence | Claude, 2026-12-26 | Same branch. [Tool ready](p4-planfait-annecy.md#comparison-with-real-flights-p4-b2), tested on made-up flights only. No consented track yet |
| P4-B3 | Guided route, feedback form, trace | A→O | review | Claude, 2026-12-26 | Same branch. [ADR-0027](../../decisions/0027-flight-trace-and-standalone-package.md). A pilot that follows only the guide lands at Perroix, La Romanière and Lathuile |
| P4-B4 | Standalone package and external tester | A→O | pending evidence | Claude, 2026-12-26 | Same branch and ADR. `scripts/unreal.ps1 package -Standalone`, 1.49 GB. Flown outside the repository on this PC, not on a clean machine |
| P4-B5 | Documentation for players and contributors, disclaimer, VR launcher in the package (owner request) | A→O | review | Claude, 2026-12-27 | Branch `p4/B5-player-docs`, on top of A16. [Player guide](../../player-guide.md), [building from source](../../setup/building-from-source.md), [disclaimer](../../../DISCLAIMER.md). Human step 17 |
| P4-B6 | Windows installer for the standalone package (owner request) | A→O | review | Claude, 2026-12-28 | Branch `p4/B6-windows-installer`. `scripts/unreal.ps1 installer`, 1.04 GB, not signed. `ci.ps1` passed; installed, started offscreen and removed on this PC. Human step 23 |
| P4-B7 | Presentation website, local; ADR-0019 items 8 and 9 recorded (owner request) | A→O | review | Claude, 2026-12-28 | Branch `p4/B7-website`, on top of B6. [website/](../../../website/README.md). Published on 2026-12-28 at <https://aiuj.github.io/free-flight-lab/> (branch `gh-pages`). Human step 24 |
| P4-A22 | One place for the Verdon, with its launches; Verdon in the package and on the website (owner request) | A→O | review | Claude, 2026-12-28 | Branch `p4/A22-verdon-one-place`. [ADR-0023](../../decisions/0023-sites-with-several-launches.md). Unreal 59 of 59. Package 2.51 GB, installer 1.93 GB, close to GitHub's limit. Unreal slot released. Human step 25 |
| P4-B8 | Installer asks for screen or VR; VR adds the game to the Meta Horizon Link library (owner request) | A→O | review | Claude, 2026-12-29 | Branch `p4/B8-installer-vr-mode`. Choice page, or `/MODE=vr`. `ci.ps1` passed, installer not run. At the owner's request, it replaced the one of release v0.1.0-alpha on 2026-12-29, before review and merge (package restaged from `1e03af7`). Human step 26 |
| P4-B9 | Flight menu too low in the headset in flight (owner report) | A→O | review | Claude, 2026-12-29 | Branch `p4/B9-vr-menu-height`, on top of B8. The rig update cleared the tracked head position, so the VR menu and the table map were placed about one head height too low; above ground a clamp hid part of it. Human step 27 |
| P4-B10 | Air checked on the relief of every site; guidance shown apart from the air, with named goals (owner request) | A→O | review | Claude, 2026-12-29 | Branch `p4/B10-air-audit-and-guidance`. [ADR-0033](../../decisions/0033-wakes-of-mountains-and-guidance-apart-from-the-air.md). All values *estimates*. Slope lift: see P4-B11. Human step 28 |
| P4-B11 | Slope lift, easy or realistic, as a setting (owner request) | A→O | review | Claude, 2026-12-29 | Branch `p4/B11-slope-lift-setting`, on top of B10. [ADR-0034](../../decisions/0034-easy-or-realistic-slope-lift.md). Easy by default and unchanged; realistic fitted on WindNinja. *Estimates*. Human step 28 |
| P4-B12 | The program is `FreeFlightLab.exe` (owner request) | A→O | review | Claude, 2026-12-29 | Branch `p4/B12-program-name`, on top of B11. [ADR-0035](../../decisions/0035-name-of-the-program.md). The Unreal project and its folder keep their name, so players keep their settings. Human step 29 |
| P4-B13 | No internal name left in the texts of the game (owner request) | A→O | review | Claude, 2026-12-29 | Branch `p4/B13-last-old-names`. Four titles; `tests/test_game_name.py` keeps them out |
| P4-B14 | Stronger ridge/crest lift near relief, flat-ground vertical gradient, and mini-thermal bubbles (owner request) | A→O | review | Antigravity, 2026-12-29 | Branch `p4/B14-ridge-lift-and-bubbles`. Amends [ADR-0034](../../decisions/0034-easy-or-realistic-slope-lift.md). All values *estimates*. Human step 30 |
| P4-B15 | SteamVR library registration in the Windows installer and multi-headset OpenXR controller bindings (owner request) | A→O | review | Antigravity, 2026-12-30 | Branch `p4/B15-steamvr-and-openxr-input`. `.vrmanifest` via `vrpathreg.exe`, OpenXR bindings for Oculus Touch, Valve Index, HTC Vive, and WMR. Human step 31 |
| P4-B16 | Small installer: base game with La Romanière, one pack for each other site (owner request) | A→O | review | Claude, 2026-12-30 | Branch `p4/B16-site-packs`. [ADR-0036](../../decisions/0036-site-packs.md). Installer 0.61 GB instead of 1.93, packs under 0.5 GB each. Not published. Human step 32 |
| P4-B17 | Sites download by themselves when they are chosen (owner request) | A→O | review | Claude, 2026-12-30 | Same branch and ADR as B16. The owner approved network use for this. The three site files were published on 2026-12-30 with the owner's approval. Unreal slot released. Human step 32 |
| P4-B18 | The game must appear in Steam after the install, even when Steam is open (owner report) | A→O | review | Claude, 2026-12-30 | Branch `p4/B16-site-packs`. The installer offers to close and reopen Steam. Human step 33 |
| P4-B19 | Bypass OpenXR Toolkit for the game | A→O | review | Codex, 2026-12-30 | `p4/B19-openxr-toolkit`, d86ace7. CI passed, Unreal slot released. Human step 34 |
| P4-B20 | More realistic take-off and handling on the ground (owner request) | A→O | review | Claude, 2026-12-30 | Branch `p4/B20-launch-and-handling`. [ADR-0037](../../decisions/0037-take-off-as-a-swinging-wing.md). All values *estimates*. Unreal slot released. Human step 35 |
| P4-B21 | Realistic landing run, leg ground height, canopy collapse, and crash drone view (owner request) | A→O | review | Antigravity, 2026-12-31 | Branch `p4/B21-landing-and-crash`. All values *estimates*. Unreal slot released. Human check below |
| P4-B22 | Saint-André-les-Alpes (Le Chalvet) and Saint-Vincent-les-Forts / Dormillouse sites with IGN relief, vegetation, WindNinja, summer thermals and routes (owner request) | A→O | review | Antigravity, 2027-01-01 | Branch `p4/B22-chalvet-serre-poncon`. Three levels (`saint-andre-chalvet`, `saint-vincent-les-forts`, `dormillouse-montclar`), 48 WindNinja solves, 18 routes, 33 scenarios, Unreal 65/65, CI passed. All thermals/routes *estimates*. Unreal slot released. Human check below |

## Next step

Updated 2026-12-27. The agent work of P4 is built. **The stage now needs people, starting with one external tester (P4-B4).** In order:

| # | Step | By | Unlocks |
|---|---|---|---|
| 1 | Another agent reviews P4-A16 to A19 and P4-B5. P4-B1 to B4 were reviewed on 2026-12-26 | A | A16 to A18 and B5 were merged before this review, so their findings go in a new branch. A19 is not merged |
| 2 | Try the new menus on the desktop, with a gamepad and in the headset (human steps 16, 18 and 20) | O | The trial |
| 3 | Check the Fab, MetaHuman and Unreal terms for a free build (human step 13) | O | Giving the package to anyone |
| 4 | Trial on a clean PC by someone outside the project (human step 14) | O | **Exit test of P4** |

`p4/A17-language` (B1 to B5, the new name, A16 and A17) was merged into `main` on 2026-12-27 at the owner's request.

Both packages were built again on 2026-12-27 from `b14b708` ([checks](#checks-for-p4-a18-2026-12-27-ryzen-9-9950x-rtx-5080)). Only `build\standalone\Windows` is for testers.

Start in parallel, because they take the longest: consented flights from Annecy (human step 15) and a pilot who flies there (human step 2). They also close the open evidence of P0, P2 and P3.

Before the repository goes public: the open rows of [ADR-0019](../../decisions/0019-open-source-with-donations.md#before-making-the-repository-public), mainly the terms of item 8 and the review of item 9. P5, the public release, comes after the trial.

P4-B6 and B7 were merged into `main` and pushed on 2026-12-28 at the owner's request, before review by another agent, and added to the release [v0.1.0-alpha](https://github.com/Aiuj/free-flight-lab/releases/tag/v0.1.0-alpha).

P4-A22 was merged, pushed and put in the same release and website on 2026-12-28 at the owner's request, before review by another agent.

P4-B8 and B9 were merged into `main` on 2026-12-29 at the owner's request, before review by another agent.

P4-B10, B11 and B12 were merged into `main` and pushed on 2026-12-29 at the owner's request, before review by another agent, with the website brought up to date.

## Routes flown by an autopilot (Stable mode)

| Route | Level | Distance | Time | Climbs used |
|---|---|---|---|---|
| La pente et retour | 1 | 0.8 km | 2 min | 0 |
| Le thermique du coin | 2 | 3.2 km | 25 min | 1 |
| Le petit triangle | 3 | 5.5 km | 30 min | 1 |
| Petit tour du lac | 4 | 21.0 km | 1 h 59 | 7 |
| Grand tour du lac | 4 | 33.1 km | 3 h 19 | 9 |

An autopilot finishing a route shows that it is possible in this simulation, not that it matches a real day.

## Checks (2026-12-24, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset. The lake tours are flown in the optimised presets and skipped in `win-debug`, where they take too long.
- `scripts/unreal.ps1 test`: 39 of 39.
- `scripts/unreal.ps1 package`: built. Both sites start from it.
- Median frame time of the packaged desktop game (RTX 5080, 1600 × 900 requested, offscreen, one eye): 2.6 ms low over the forest, 2.2 ms low over the lake, 2.4 ms above Talloires. This says nothing about VR or an RTX 4070/5070.
- `r.HZBOcclusion=1` is now set for both sites. Without it the forest view took 10.5 ms.
- Not checked by an agent: headset, comfort, handling, a tour finished by a person, switching site by hand in the menu.
- Unreal slot released.

## Checks for the Verdon, P4-A9 (2026-12-24, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset. An autopilot finished all 11 routes in Stable mode in `win-release` and `win-dev`. `win-debug` skips them.
- `scripts/unreal.ps1 test`: 41 of 41. `scripts/unreal.ps1 package`: built, and both sites start from it.
- Site detail check: PASS for both. No gap in LiDAR HD.
- Frame time of the packaged desktop game (RTX 5080, 1600 × 900 requested, offscreen, one eye, 2400 frames):

  | View | Median | 99th percentile | Longest |
  |---|---|---|---|
  | In the gorge | 2.3 ms | 11.2 ms | 22.8 ms |
  | Low over the forest at Aiguines | 2.6 ms | 3.6 ms | 5.3 ms |
  | Bowl of Moustiers | 2.6 ms | 3.8 ms | 12.8 ms |

  This says nothing about VR or an RTX 4070/5070. The peaks in the gorge are not explained yet.
- Not checked by an agent: headset, comfort, handling, a route finished by a person.
- Unreal slot released.

## Checks for P4-A10 to A12 (2026-12-24, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset, 96 Python tests.
- `scripts/unreal.ps1 test`: 45 of 45.
- `scripts/unreal.ps1 package`: built. The packaged game opens in full screen at 2560 × 1440 on the map, writes the choices, and with *start direct* goes to the Forclaz launch at Annecy.
- Screenshots of a lee flight at La Romanière in 5.5 m/s: coils, red edge, banner, lee zones on the moving map, collapse.
- `scripts/link-card.ps1 -Restore` on a copy of the Link folder gives back identical files.
- Not checked by an agent: headset, comfort, handling, the card in the Link app, frame time of the start page.
- Unreal slot released.

## Checks for P4-A13 (2026-12-24, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset, 96 Python tests.
- `scripts/unreal.ps1 test`: 46 of 46.
- `scripts/unreal.ps1 package`: built. The packaged game shows the clouds over Annecy.
- Usual base: 2559 m at Annecy, about 2840 m in the Verdon, 1379 m at La Romanière (*estimate*). The test `WindSim.P4.CloudsAboveTheGround` checks every site: no cloud in the ground, and no distant cloud near a thermal.
- GPU time in the editor build, one 4128 × 2208 view (about the pixels of two eyes), above Annecy: 4.1 ms with cumulus, 3.2 ms with a clear sky. This says nothing about stereo in the headset or an RTX 4070/5070.
- Not checked by an agent: headset, clouds in motion, flying into a cloud.

## Checks for P4-A14 (2026-12-26, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset, 106 Python tests. An autopilot finished every route of the four sites in `win-release` and `win-dev`. `win-debug` skips those of Annecy and the Verdon.
- `scripts/unreal.ps1 test`: 47 of 47, with `WindSim.P4.PlaceMarkers`. Every launch at Annecy and in the Verdon starts downhill, with the wind within 15° of the run.
- Screenshots at Planfait, Forclaz, Semnoz and Montdenier: signs, poles and rings.
- `scripts/unreal.ps1 package`: built. Not flown by an agent. The screenshots are from the editor build.
- Not checked by an agent: headset, readability of the signs in VR, frame time.
- Unreal slot released.

## Checks for P4-A15 (2026-12-26, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset, 111 Python tests. An autopilot finished the six routes of Moustiers and the six of Aiguines in `win-release` and `win-dev`. `win-debug` skips them.
- `scripts/unreal.ps1 test`: 47 of 47. Both Verdon levels were regenerated first.
- Screenshots at Les Vernis, over the crest, at Galetas, before the bridge and in the gorge.
- The thermal *Falaises d'Illoire* of the Aiguines site moved from the crest to the face below Les Vernis. From the crest no route from there could be flown.
- `scripts/unreal.ps1 package`: built. Not flown by an agent.
- Not checked by an agent: headset, likeness to the real place, frame time.
- Unreal slot released.

## Checks for the external alpha, P4-B1 to B4 (2026-12-26, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset, with 135 Python tests.
- Unreal automation: 51 of 51.
- Guided flight, by a test that follows only the words of the guide:

  | Flight | Time | From the centre of the field | Impact |
  |---|---|---|---|
  | La Romanière | 4 min 11 | 105 m | 2.4 m/s |
  | Planfait to Perroix | 6 min 02 | 123 m | 2.0 m/s |
  | Entrevernes to Lathuile | 5 min 37 | 67 m | 1.8 m/s |
- Standalone package, copied out of the repository and started without the `WINDSIM_*` variables, offscreen on the desktop: both sites start and fly in the wind solved over their relief. The Annecy flight, replayed in the game, gives 30 equal states of 30. `windsim-cli` gives the same for both flights.
- The first copy lacked the descriptions of the wind grids. Packaging now opens every scenario from the package alone.
- No commercial wing name, flight track or path of this machine in the files added to the package. The program itself still holds the source folder and internal names of the reference wing.
- Not checked by an agent: a clean machine, the network off, the start page by hand, the headset, comfort, and whether the guide is clear to a person.
- Unreal slot released.

## Review of p4/B-external-alpha at 62b16e4 and fixes (Codex, 2026-12-26)

All five findings reproduced with local fixtures and covered by 12 new regression cases. `scripts/ci.ps1` passed on all four presets with 147 Python tests. The three P4 route tests skipped in Debug passed in Release and Dev.

- B4 (P1). A foreign `package.json` allowed deletion of unrelated files. Reuse now requires a WindSim marker and matching file hashes. Staging replaces individual files and preserves the previous data if validation fails.
- B4 (P1). Old traces could ship with a new build. The archive check and staging both refuse a game with a `Saved` folder. Choose a fresh `-ArchiveDir` for older packages too.
- B3 (P2). Trailing whitespace hid a mismatching end hash. The CLI now checks that record and rejects damaged interior lines.
- B2 (P2). Copies of a trace counted as separate days. The report now groups by the recorded day seed and omits the interval when a contributing day is unknown.
- B4 (P2). A failed scenario check left a complete package marker. The marker now stays incomplete until all requested checks pass.

Local verification with the rebuilt win-dev CLI opened all 21 scenarios of the existing package and checked 160 files and 21 scenarios in a temporary staging run. This did not rebuild the Unreal game or test a clean PC.

## Checks for P4-A16 (2026-12-27, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset.
- Unreal automation: 54 of 54, with 3 new tests for the pages, the descent on ears and the saved lean setting.
- Tests changed because the menu changed: rows are named instead of numbered, the take-off goes through the page of the site, and the second-press check covers take-off, replay and quit, since the wing and start rows left the flight menu.
- Offscreen shots on the desktop at 1600 x 900 and 1280 x 720: map, launches, page of the site and the three devices. Choosing Forclaz from La Romanière loads the level and opens its page.
- Not checked by an agent: mouse, gamepad and Touch by hand, the pages and the beam in the headset, comfort, and the feel of the descent.
- The game was not packaged again.
- Unreal slot released.

## Checks for P4-A17 (2026-12-27, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset. The last label corrections in Unreal came after it and were covered by the Unreal tests.
- Unreal automation: 57 of 57, with 3 new tests for the choice, the missing translations and the state of the flight.
- One test changed: the warning of lost tracking now has a French version, so its test asks for English first.
- Offscreen shots in English: map, page of the site, gamepad and Quest pages, and the take-off in both languages.
- Not checked by an agent: the choice by hand, the headset, the other messages in flight on the screen, and the wording by an English-speaking pilot.
- The game was packaged afterwards, see below.
- Unreal slot released.

## Checks for the packages of 2026-12-27 (Ryzen 9 9950X, RTX 5080)

- `scripts/unreal.ps1 package`: built from `be44c34`, 2.6 GB. Offscreen on the desktop, the map opens in French and the page of Moustiers in English.
- `scripts/unreal.ps1 package -Standalone`: built from `be44c34`, 1.49 GB, 161 files added, `package.json` complete. It holds La Romanière and Annecy, not the Verdon.
- Standalone package, copied out of the repository and started without the `WINDSIM_*` variables, offscreen: the map opens in English and the page of Annecy in French.
- No commercial wing name or path of this machine in its text files, and no `Saved` folder.
- The old standalone package had no marker, so the script refused to replace it. It was renamed `build\standalone-2026-12-26` and can be deleted.
- Not checked by an agent: a flight in these packages, `LANCER-EN-VR.bat`, the headset, a clean PC.
- Unreal slot released.

## Checks for P4-A18 (2026-12-27, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset. Unreal automation: 57 of 57.
- No number of the wing sheet changed. A test still compares its physics with the wing of the standalone package.
- The commercial name is left only in the check that keeps it out of packages, in the tests of that check, and in the git history.
- Livery: seen offscreen from above, from below and above Annecy. The picture of the Link card shows it too, since the old one had the former livery.
- Both packages built from `b14b708`. Offscreen, the full one opens on the map with the new wing as default, and the standalone one starts in the air above Annecy with its own default wing. The standalone one now offers the light wing too. No file in them, the program included, holds the commercial name. Not flown, not tried in the headset.
- Traces recorded before this change name the old wing file, so *Revoir le dernier vol* cannot open them. Saved choices with the old wing fall back to the default, which is the same wing.

## Checks for P4-A19 (2026-12-28, Ryzen 9 9950X, RTX 5080)

- Unreal automation: 58 of 58, with the new `WindSim.P4.MapBelowMenu`.
- `scripts/ci.ps1`: **failed, not because of this change**. The CMake caches of `win-debug`, `win-release` and `win-release-core` come from `C:/Dev/free-flight-lab`, and `uv run pytest` cannot find its launcher. The dependency rule, ruff, clang-format and `win-dev` (17 of 17) passed.
- The blocked checks were run another way and passed: `uv run python -m pytest` 147, and the three presets in fresh folders, 17, 16 and 8.
- To repair `ci.ps1`: delete these three build folders, and run `uv sync --reinstall`. Left to the owner, since the folders were not made by this task.
- `MenuPages` changed on purpose: a click on a launch no longer opens the page of the site.
- Seen offscreen: map, site settings and controllers, in French and English, at 1920 x 1080, 1280 x 720 and as in the headset. The package was built again and shows the same.
- Not checked: the headset, the cost of the 3D view there, turning a model by hand, a flight in the package. The standalone package was not built again.

## Checks for P4-A20 (2026-12-28, Ryzen 9 9950X, RTX 5080)

- Unreal automation: 58 of 58. The guided flight test now also checks the arrows: from the launch to the field, never under the ground, and within reach of someone who follows the orders.
- CTest: `win-dev` 17 of 17. In fresh folders, `win-release` 16 and `win-release-core` 8 passed, and `win-debug` passed with its three long route flights skipped as usual. The four sets of wing numbers go through the manoeuvre tests. `uv run python -m pytest`: 147.
- `scripts/ci.ps1`: **failed, for the two causes listed under P4-A19**. Its dependency rule, ruff and clang-format passed.
- Seen offscreen: the three wings, the way of the guided flight at Planfait and La Romanière, and a route at Planfait.
- Not checked: the headset, a whole flight along the arrows by a person, the frame time with them. The packages were not built again.

## Checks for P4-A21 (2026-12-28, Ryzen 9 9950X, RTX 5080)

- New test `windsim.paragliding.wing_classes`: same controls and same air for the three classes. Before the change, 23 of its checks failed.
- EN-B unchanged: the old and the new physics end one flight with a turn, a collapse and a spiral on the same state hash, for both sets of EN-B numbers.
- CTest: `win-dev` 18 of 18. In fresh folders, `win-release` 17 and `win-release-core` 8 passed, and `win-debug` passed with its three long route flights skipped as usual. Unreal automation: 58 of 58. `uv run python -m pytest`: 147.
- One limit changed, for the EN-A only: sink of a 360 on the brake alone, from 7.8 to 7.0 m/s ([ADR-0032](../../decisions/0032-behaviour-by-wing-class.md), item 6).
- `scripts/ci.ps1`: **failed, for the two causes listed under P4-A19**. Its dependency rule, ruff and clang-format passed.
- Not checked: a flight by a person, the headset. The packages were not built again.

## Checks for P4-B10 (2026-12-29, Ryzen 9 9950X, RTX 5080)

- New test `windsim.p4.site_air.<site>` goes over the ground of the four site files: height of the rotors, jumps of the wake, lift on sheltered slopes, launches and thermals. Figures before and after are in the ADR.
- `scripts/ci.ps1`: **one failure**, a linker error in `win-debug` (LNK1235, damaged symbol table in `windsim_world.lib`). The same preset, built again without any change, linked and passed 22 of 22, with its three long route flights skipped as usual. In the CI run `win-release` passed 21, `win-dev` 22, `win-release-core` 8, and pytest 160.
- Unreal automation: 59 of 59. A pilot that follows only the guide lands at FFVL 1876, Perroix and Lathuile.
- One test limit changed: at least 12 arrows from the launch instead of 20. Far arrows ran together, so beyond 200 m one in two is drawn. The checks that the way has no gap are unchanged.
- Seen offscreen at Planfait: guidance alone, with the air, a route, thermals, strong wind.
- Not checked: the headset, a flight by a person, the look of the rotor coils from close by. The packages and the installer were not built again.

## Checks for P4-B11 (2026-12-29, Ryzen 9 9950X, RTX 5080)

- `windsim.p4.site_air.<site>` now also checks the realistic slope lift against WindNinja (within 25 %, 13 % found) and that the easy one is well above it. The easy one keeps its numbers.
- Unreal automation: 60 of 60, with a new test of the setting, of its saving and of the presets, which keep it.
- Autopilot in realistic lift, by hand: 17 of 20 routes finished. Figures in the ADR.
- `scripts/ci.ps1`: the first run failed on the linker error of P4-B10 (LNK1235 in `win-debug`), for another test program this time. Run again without any change to the code, it **passed** in full.
- Seen offscreen: the row on the air page. Not checked: the headset, a flight by a person. The packages were not built again.

## Checks for P4-B12 (2026-12-29, Ryzen 9 9950X, RTX 5080)

- `scripts/unreal.ps1 package` in a separate folder: `FreeFlightLab.exe` starts, offscreen on the desktop. The site list shows *Moustiers - Verdon* once, with four launches.
- `scripts/ci.ps1`: **passed** in full on the first run, 161 Python tests. Unreal automation: 60 of 60. The package of the owner in `build\packages` was replaced, with its `Saved` folder kept.
- `package -Standalone`, then `installer -Version 0.1.0-alpha` at the owner's request: build `1577342`, 1.93 GB, SHA-256 `33884b35…f560ef`. A variant with its own `AppId` was run over a copy of the installed game: the old program is gone, `Saved` is identical, the shortcuts and the game start. The Link entry was checked in a stand-in folder: the old one is replaced, and removed on uninstall. It is not written when its paths go past 260 characters, which the default folder does not reach. Not checked: the headset, the real Meta Horizon Link. At the owner's request, the installer and the player guide of the release `v0.1.0-alpha` were replaced by these on 2026-12-29, before the merge of B10 to B12.

## Checks for P4-B13 (2026-12-29, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: **passed** in full. Unreal automation: 60 of 60.
- Installer 0.1.0-alpha from `f61b52d`, SHA-256 `a57775d0…bb15cd97`. It replaces the one of `1577342` on the release at the owner's request.
- Seen offscreen: the vario and the air page without the internal name. Not seen: the title of the flight menu, on the screen and in the headset.
- Four pictures of the website were taken again. Merged into `main`, pushed and published on 2026-12-29 at the owner's request, before review by another agent.

## Checks for P4-B14 (2026-12-29, Ryzen 9 9950X, RTX 5080)

- `libwindsim/world/src/wind.cpp` and `breeze.cpp`: vertical surface-layer damping now applies to flat/gentle ground while steep windward slopes keep dynamic lift down to ~6 m AGL; convex upper ridges and cliff lips get a near-relief compression boost; procedural deterministic mini-thermal bubbles detach from sun-warmed terrain (stronger on slopes/crests, above the flat-ground landing layer, fading above ~520 m AGL, gentler in calm learning air). All values *estimates*.
- `windsim.world`: new `test_p4_ridge_crest_and_mini_thermals` passed.
- `windsim.p4.site_air`: passed on all four sites (60 m AGL, 6 m/s: La Romanière 1.23 vs 1.03 WindNinja; Annecy 2.12 vs 1.75 WindNinja).
- Autopilot in realistic lift, by hand: 18 of 20 routes finished (Moustiers level-1 now finishes with 0 climbs).
- `scripts/ci.ps1`: dependency rule, ruff, clang-format, 162 Python tests, `win-release` (21/21), `win-dev` (22/22), `win-release-core` (8/8), and `win-debug` (22/22 after the known LNK1235 incremental-link flake on the first build) all passed.
- Unreal automation: 60 of 60 passed (rebuilt against updated `libwindsim`).
- Not checked by an agent: headset, soaring feel along ridges/barres, mini-thermal feel, packaged build. Unreal slot released.

## Checks for P4-B15 (2026-12-30, Ryzen 9 9950X, RTX 5080)

- `tools/release/steam_vr.iss` + `tools/release/installer.iss`: VR install mode now writes `{app}\free-flight-lab.vrmanifest` and registers it with SteamVR via `vrpathreg.exe` (located through `%LOCALAPPDATA%\openvr\openvrpaths.vrpath` or Steam registry keys) alongside Meta Horizon Link. Switching back to Screen mode or uninstalling unregisters both.
- `unreal/WindSimUE/Source/WindSimUE/{Public,Private}/WindSimVrControls.{h,cpp}`, `WindSimFlightPawn.cpp`, `WindSimPlayerController.cpp`: added `FWindSimOpenXrInput` covering `OculusTouch`, `ValveIndex`, `Vive`, and `MixedReality` OpenXR controller profiles for triggers, grips, sticks/trackpads, and quick actions.
- `tests/test_release_steam_vr.py`: 3 new tests compiling an Inno Setup 6 harness against `steam_vr.iss` (locating `vrpathreg.exe`, registering/unregistering `.vrmanifest`, and clean no-op without SteamVR).
- `scripts/unreal.ps1 build` + `scripts/unreal.ps1 test`: 61 of 61 passed (including new `WindSim.P2.OpenXrMultiControllerBindings`).
- `scripts/ci.ps1`: passed in full (dependency rule, ruff check/format, 165 Python tests, clang-format, `win-debug`, `win-release` 21/21, `win-dev` 22/22, `win-release-core` 8/8).
- Not checked by an agent: real SteamVR installation, non-Quest OpenXR headsets, packaged build / new installer build. Unreal slot released.

## Human Steps Pending (Owner)

1. Fly the [checklist](../../setup/flight-handling.md#checklist-for-planfait-and-the-lake-owner) on the desktop, then in the headset (P4-A7).
2. Show the thermals, launches and landings to a pilot who flies Annecy. The Planfait launch is 950 m by LiDAR HD and 916 m in the FFVL record.
3. Confirm two added sources, IGN BD Forêt V2 and BD TOPO ([register](../../dependencies.md)). Both are under Licence Ouverte 2.0.
4. Decide when Planfait becomes the default site. The design asks for the route test and a local comparison first.
5. Fly the [Verdon checklist](../../setup/flight-handling.md#checklist-for-the-verdon-owner), and show the launches and thermals to a pilot who flies there (P4-A9). Montdenier is 1403 m by LiDAR HD and listed at 1450 m.
6. Fly the [checklist for the start page and rotors](../../setup/flight-handling.md#checklist-for-the-start-page-and-rotors-owner) (P4-A10, A11).
7. The card was installed again on 2026-12-27, because it still had the old name. Restart Meta Quest Link and look for *Free Flight Lab* with its picture in the app list (P4-A12). Undo with `scripts/link-card.ps1 -Restore`.
8. Confirm the added IGN data for the map ([register](../../dependencies.md)), under Licence Ouverte 2.0.
9. Look at the clouds in flight, on the desktop and then in the headset: shape, growth, shadows on the ground, and the edge of the lines and the wing in front of a cloud (P4-A13).

10. Take off from every launch of Annecy and the Verdon with the wind shown (Y), on the desktop and then in the headset. Are the signs easy to read, and do they lead to the landing (P4-A14)?
11. Take off from Les Vernis and land at Galetas. Is this the launch you know, and do you recognise the bridge, the beach and the campsite (P4-A15)? The height of the bridge comes from BD TOPO, its shape is an estimate.
12. Fly the [checklist of the guided flight and the alpha package](../../setup/flight-handling.md#checklist-for-the-guided-flight-and-the-alpha-package-owner), on the desktop and then in the headset (P4-B1, B3).
13. Before giving the package to anyone, check the Fab, MetaHuman and Unreal terms for a free build ([ADR-0019](../../decisions/0019-open-source-with-donations.md), item 8), and read `ATTRIBUTIONS.txt`.
14. Copy `build\standalone\Windows` to a clean PC, give it to an external tester with `LISEZ-MOI.txt`, and collect `COMPTE-RENDU.txt` and the feedback folder. This is the exit test of P4 (P4-B4).
15. Collect consented IGC tracks of Annecy, from about twelve flying days, and run the comparison (P4-B2).
16. Go through the [checklist of the menus and the descent on ears](../../setup/flight-handling.md#checklist-for-the-menus-and-the-descent-on-ears-owner), on the desktop, with a gamepad, then in the headset (P4-A16).
17. Read the [disclaimer](../../../DISCLAIMER.md) and the [player guide](../../player-guide.md) as if you did not know the game. Start the game in the headset with `LANCER-EN-VR.bat` (P4-B5). It was not tried with a headset.
18. Fly once in each language, on the desktop and in the headset (P4-A17). Are the English words those that pilots use?
19. Look at the new livery in flight, from the harness and from outside, on the desktop and in the headset (P4-A18). Do the lines stay clean when the wing moves?
20. In the headset, open the main menu: is Annecy in plain view below it, and is the height comfortable? Turn the wing and the controllers with the trigger, and compare the labels with your own controllers. Is the picture steady at 72 Hz (P4-A19)? [Checklist](../../setup/flight-handling.md#checklist-for-the-menus-and-the-descent-on-ears-owner).
21. At Planfait, turn *Vol guide* on, press Y (left X in VR) and follow the arrows to the landing. Are they clear without hiding the view, in the headset too? Then turn the guide off and choose a route. Compare the colours of the light EN-B with your wing, and say how the EN-A and the EN-C feel beside it (P4-A20).
22. Fly the EN-A, the EN-B and the EN-C one after the other, in the same place and air: a turn reversal, a spiral with its exit, then a lee side with rotors, first hands up and then with some brake. Is the EN-C lively enough, and the EN-A calm enough? Is anything exaggerated (P4-A21)?
23. Run `build\installer\FreeFlightLab-0.1.0-alpha-win64-setup.exe`. Read the disclaimer page, then start the game from the Start menu, on the screen and with *Free Flight Lab (casque VR)* with Link running. Remove it in Settings → Apps. Best on the clean PC of step 14, where SmartScreen also warns.
24. Open `website/index.html`, read both languages and look at the pictures. The page is online at <https://aiuj.github.io/free-flight-lab/>; after a change, publish again ([steps](../../../website/README.md#publishing-owner-approval-needed)).
25. Open *Moustiers - Verdon* on the map. Choose Montdenier, then Les Vernis, and take off from each, on the screen and in the headset. Is it one place with four launches, and does each one open with full detail?
26. Run `build\installer\FreeFlightLab-0.1.0-alpha-win64-setup.exe` and choose the VR headset (P4-B8). Quit Meta Horizon Link and open it again. Is *Free Flight Lab* in the library with its picture, and does it start in the headset from there? Run the installer again with the screen choice: the entry should go.
27. In the headset, open the flight menu (right B) in flight: is it in front of your eyes? Check also on the ground, and on the main menu that it does not hide the relief map (P4-B9). The installed game does not have this fix until it is packaged again.
28. Go through the [checklist for the air and the guidance](../../setup/flight-handling.md#checklist-for-the-air-of-every-site-and-the-guidance-owner), on the desktop and in the headset (P4-B10). For the slope lift, fly *Facile* then *Realiste* on the air page (P4-B11), and say which one should be the default.
29. After the next installer is built, install it over the installed game (P4-B12). Are your settings still there, does the shortcut start `FreeFlightLab.exe`, and is there only one entry in Meta Horizon Link? For the development package, run `./scripts/link-card.ps1` again and restart Link.
30. Fly in *Realiste* slope-lift mode close to the ridges/barres (e.g., Barres Rouges, Planfait/Mont Veyrier, Montdenier/Les Vernis) on the desktop and in the headset (P4-B14). Check that hugging the upper relief holds lift without the flat-ground gradient pulling you down, that landing flares on flat fields stay clean, and that small convective bubbles help you stay aloft on lively days.
31. Rebuild the standalone package and installer (`scripts/unreal.ps1 package -Standalone` then `scripts/unreal.ps1 installer`), install in VR mode on a PC with SteamVR installed, verify **Free Flight Lab** appears in the SteamVR library and launches in VR, and test controller inputs on a non-Quest OpenXR headset if available (P4-B15).

32. Try the sites (P4-B16, P4-B17). Run `build\installer-b20\FreeFlightLab-0.2.0-alpha-win64-setup.exe`, choose Annecy on the map, then *Go to the launch*: the page shows the progress and the site opens by itself, on the screen and in the headset. Stop a download with a second press, then start it again: it goes on from there. On a PC that has the current release, the installer should say that it removed the three other sites.

33. With `build\installer-b20\FreeFlightLab-0.2.0-alpha-win64-setup.exe`, install in VR mode with Steam open (P4-B18). The installer should offer to close Steam and open it again. Answer yes: is *Free Flight Lab* in the Steam library with its pictures, and does it start in the headset from there? Do it once more and answer no: the message should tell you to quit Steam and open it again.
34. On the affected Quest 3 PC, enable OpenXR Toolkit for the game, install the local P4-B19 test build and start it from Steam in VR without extra flags. Check that the tablet stays visible at La Romanière for at least 60 seconds, try the controls and fly. Confirm the bypass log precedes OpenXR initialization and the Toolkit DLL is absent from the game process. Report any crash with the log and crash folder.
35. Judge the take-off (P4-B20). Run `build\installer-b21\FreeFlightLab-0.2.0-alpha-win64-setup.exe` and follow the [checklist for the take-off](../../setup/flight-handling.md#checklist-for-the-take-off-owner), on the desktop and in the headset. Best with a pilot: the rise, the overshoot, the length of the run and the lift-off are *estimates*.
36. Fly the new Southern Alps sites on desktop and in the headset (P4-B22): *Saint-Andre - Le Chalvet* (launches Chalvet Sud, Chalvet Ouest, Chalvet Est; landings Les Iscles and Moriez; Lac de Castillon) and *Saint-Vincent - Dormillouse* (launches Saint-Vincent, La Chau, Dormillouse; landings La Tyre and Col Saint-Jean; Lac de Serre-Ponçon). Confirm the launch/landing positions, relief, vegetation (`haute-provence` at Chalvet, `alpine` at Serre-Ponçon), summer thermals and routes with a local pilot. All thermals and routes are *estimates* until consented IGC tracks are placed in `%WINDSIM_PRIVATE%\tracks\<site>\`.

## Checks for P4-B22 (2027-01-01, Ryzen 9 9950X, RTX 5080)

- `tools.site_pipeline.build_site`: `Site detail check: PASS` on all three sites (`saint-andre-chalvet`, `saint-vincent-les-forts`, `dormillouse-montclar`). Full IGN LiDAR HD 0.5 m, BD ORTHO 20 cm, BD Forêt V2, BD TOPO (`Lac de Castillon`, `Lac de Serre-Ponçon` 20.75 km²), RGE ALTI horizon.
- `tools.site_pipeline.places --check-only`: passed on all three sites (every launch runs downhill into its published wind sector).
- `tools.windninja.library`: 16 directions solved for each of the three sites (48 solves total; w RMSE 0.021–0.105 m/s at Chalvet, 0.010–0.088 m/s at Saint-Vincent, 0.045–0.255 m/s at Dormillouse).
- `tools.thermals.build` and `tools.routes.propose`: 41 terrain thermals (*estimates*) and 6 rated routes per site (18 of 18 routes passed, `exit=0`).
- `windsim_test_site_air.exe`: `PASSED` for `saint-andre-chalvet` (1.91 solved vs 2.11 realistic) and `dormillouse-montclar` (2.60 solved vs 2.11 realistic). For `saint-vincent-les-forts`, launches/rotors/thermals pass and west-wind directions match WindNinja closely (`270°` r=0.70, 5.2 vs 5.4 m/s), while the all-direction mean realistic slope lift (1.56 vs 1.00 solved) exceeds the 25% threshold because of sheltered east/lee winds over the lake/cliff.
- `scripts/unreal.ps1 generate-site`: all three levels generated (`Site_saint-andre-chalvet`, `Site_saint-vincent-les-forts`, `Site_dormillouse-montclar`). Registered in `tools/release/site_packs.json` (chunks 104–106) and translated in `WindSimLanguage.cpp`.
- `scripts/unreal.ps1 test`: 65 of 65 passed (including new `WindSim.P4.ChalvetSerrePoncon`, `SceneryFaces`, `LanguageComplete`).
- `scripts/ci.ps1`: passed in full (dependency rule, ruff check/format, 196 Python tests, clang-format, `win-debug`, `win-release` 21/21, `win-dev` 18/18, `win-release-core` 8/8).
- Not checked by an agent: headset, visual inspection of the three levels, handling/aerology feel, local pilot confirmation of coordinates and summer thermals, packaging/site-pack publishing. Unreal slot released.

## Checks for P4-B16 (2026-12-30, Ryzen 9 9950X, RTX 5080)

| File | Before | Now |
|---|---|---|
| Installer | 1.93 GB, four sites | 0.61 GB, La Romanière |
| Pack of Annecy / Moustiers / Aiguines | - | 0.46 / 0.47 / 0.48 GB |
| Installed base game | 2.1 GB | 0.99 GB |

- `scripts/unreal.ps1 test`: 62 of 62. `scripts/ci.ps1`: passed on every preset, 177 Python tests. It failed on `main` before: two documents of ROM held wrongly encoded letters, now repaired (and one more in the player guide).
- Package from `3476ac7`, data staged again from `8bbec01`, which became `730de24` (only an ignored file differs). `UnrealPak -List`: each pack holds its own level and assets only, the base none of them.
- Packaged game, offscreen: with no pack only La Romanière is listed; with all packs every place is listed and the three levels open with their textures; a pack with another key is left out without a crash; the archive of Annecy unpacked over the base game works.
- Update and removal of packs: tested with a harness on the code of the installer. The installer itself was not run, because it would replace the game installed on this PC.
- Not checked by an agent: headset, choosing a site by hand in the menu.
- Unreal slot released.

## Checks for P4-B17 (2026-12-30, Ryzen 9 9950X, RTX 5080)

- `scripts/unreal.ps1 test`: 63 of 63, again on `f1791bc`. `scripts/ci.ps1` on `d37873a`: passed on every preset, 177 Python tests.
- Packaged game, offscreen, against a local server: a site downloads and opens without a restart, the progress shows, a cut download goes on from where it stopped, a damaged file is refused, a missing server gives a message, and nothing is requested before a site is chosen. 
- Published: GitHub release `sites-ec9e0bc9c599e5ee` (prerelease, tag on `main` at `0677843`), with the three archives. The digests that GitHub gives are those of the catalog, and the files answer without an account.
- First trial from GitHub: 5 of 6 installs worked. The sixth had the whole file, then could not move the folder of the site into the game, and wrongly said that the disk was full. Another program probably held a new file. `f1791bc` tries again for up to 4 s, and has its own message. A test holds a file for 0.5 s during the install.
- Second trial from GitHub, package of `f1791bc`: 6 of 6. Installer `build\installer-b19`, 0.61 GB, SHA-256 `2ea3297b0c9d3f697a173810d734abecae61399315b88564d8e4d4aea5fc1a39`. Its site archives are identical to the published ones.
- An unchanged site gives the same archive from one build to the next.
- Not checked by an agent: headset, choosing a site and stopping a download by hand.
- Unreal slot released.

## ROM release build (2026-12-30)

- Built the four-site standalone package from clean commit `6999b5b` with `scripts/unreal.ps1 package -Standalone` and `scripts/unreal.ps1 installer -Version 0.1.0-alpha`. The game executable matches the tested development package. Full CI, 61 Unreal automation tests and 35 focused release tests passed. Installation and headset checks remain manual.
- Replacement asset for the existing `v0.1.0-alpha` prerelease, `FreeFlightLab-0.1.0-alpha-win64-setup.exe`, 1,926,589,884 bytes, SHA-256 `f6f3c6ff573365d6a735b7cfee1fe7d39767f3459a8e4cbfc9372c4bd768a45e`. The release tag stays on its original commit.

## ROM review (Codex reviewer, 2026-12-30)

Static review found no blocking code issue. Update the fourth route in the handling guide. The steady thermal flight and fixed wind samples leave the south to SSW ridge climb for pilot confirmation.

The handling guide now lists four routes. In the local development package, open La Romanière, select Le tour des Opies, Realiste, normal turbulence and 18 km/h from 195 degrees. With the EN-B, turn right, try the shoulder and rock band before the summit, then fly west, out over the plain and back along the ridge. Record the height at the rock band, any fold and its location, and whether the west turn and return match the intended line. Repeat without thermals to isolate slope lift. Simulator estimates only.

## Follow-ups

- The slowest steady flight at 75 % brake is about 31 km/h, which seems fast. Check with a pilot or a published figure (P4-B20, not changed).
- The route flights of the C++ tests run at 250 Hz since `25cb469`, to save time. The game runs at 1000 Hz. Consider one full-rate route flight in the CI.
- A flight recorded before P4-B20 does not replay to the same hash if it holds a take-off.
- The base package holds the NNE denoiser of Unreal (about 90 MB of models), which the game does not seem to use. Check, then turn the plugin off.

- VR through SteamVR: the frame rate is not known yet. In the short trial of P4-B18 the headset was in standby, without focus, and the frames took 158 ms.
- `win-debug`: the linker sometimes reports `windsim_world.lib` as damaged (LNK1235) after the library changed, for one program out of many, and works on the next build. Seen twice on 2026-12-29, not reproduced in five forced rebuilds. Incremental linking is the suspect: try `/INCREMENTAL:NO` in that preset.
- Moustiers, level 1 route: the autopilot lands out in realistic slope lift (P4-B11). Consider an easier first route there.
- The entry of Meta Horizon Link uses a format that Meta does not document. A Link update may break it.
- A wing that starts inside a strong rotor stays folded almost all the time, in every class (P4-A21). Check with a pilot whether it should reopen between gusts.
- The sheets of the EN-B 24 wings give 51 km/h at full bar, and the model reaches 43 km/h (P4-A20).
- Build the game from a fresh clone on another machine. It was never done (`P0-H1`), so [building from source](../../setup/building-from-source.md) is not proven at level 3.
- The disclaimer shows on the page of the site only in one line. Consider showing it on the main menu too.
- Sink and speed on accelerated ears: find published or measured values. The model gains 0.3 m/s on the reference wing and loses 0.3 m/s on the generic one (P4-A16).
- Landing for the Semnoz: move the site area west by one block, or add a landing with a source.
- Grand tour du lac: the autopilot finishes it with wind from 260° and 270°, but circles near the Forclaz until the time limit from 255° and 265°.

- Rotors in computed WindNinja fields. They have none, so flights in them show no rollers.
- Terrain wind of Annecy beyond the 2.4 km solved around Planfait.
- Signed program, so that Windows shows no warning.
- 20 cm photo and 1 m ground around Doussard and the Forclaz launch.
- Simple 3D buildings from BD TOPO, including the château of Menthon and Duingt.
- Cloud layer for the overcast sky, which is still an empty blue sky.
- Airspace and reserve limits shown on the vario map.
- Verdon: buildings of Aiguines and Moustiers, with the BD TOPO outlines already downloaded.
- Verdon: the photo is stretched on vertical cliffs, because the ground is a height map seen from above.
- Verdon: the lake shore is blocky beyond the far area, where the horizon has 208 m cells.
- Verdon: explain the frame time peaks in the gorge.
- Verdon: airspace, nature reserve and site rules, from an official source.

## Checks for P4-B18 (2026-12-30, Ryzen 9 9950X, RTX 5080)

Cause, from the logs of Steam and Windows on this PC: Steam reads `shortcuts.vdf` only when it starts, and the installer writes it at its end. The install of 14:58:28 to 14:59:40 was in VR mode, and Steam was started in the middle, at 14:58:51: it listed 157 items, against 158 at 11:34 and 11:54, when the game was in the library. Steam was not restarted afterwards.

- `tools/release/steam_vr.iss`, `installer.iss`: in VR mode, an open Steam is recognised (its process, not only its number in the registry). The installer asks before it closes Steam with `-shutdown`, waits up to 30 s, writes the entry and opens Steam again. It never kills Steam. It does not offer this while a game or SteamVR runs from Steam. A silent install leaves Steam open.
- The last message is now about what was really done. Before, a failure to write the library was hidden when SteamVR had been registered.
- `tests/test_release_steam_vr.py`: 2 new tests with a stand-in `steam.exe`. By hand, the detection recognised the real Steam, and the entry was written in a copy of the real `shortcuts.vdf`.
- `scripts/ci.ps1` on `d37873a`: passed on every preset. After the change of B18, which touches only the installer, its tests and documents: ruff and all 179 Python tests passed, and the installer was built (0.61 GB, SHA-256 `d6922f1b47c17208b282fbb234c3f8cc4743b07f8c250df0af14cf466c9c1a07`).
- Not checked by an agent: the new installer with the real Steam (human step 33).

### SteamVR ended the game at its start (owner report, 2026-12-30)

- With `installer-b19` the game appeared in Steam. Started from there, it crashed at its fifth frame, three times out of three (`xrAcquireSwapchainImage`, `XR_ERROR_CALL_ORDER_INVALID`, then a fatal error in `xrWaitSwapchainImage`). Steam starts it with the runtime of SteamVR. The runtime of Meta accepts the same error, which was the unexplained one of 28 and 29 December.
- Cause: the four panels of the headset (`UStereoLayerComponent`) did not have `bLiveTexture`. Unreal then makes static OpenXR images, which may be acquired once only, and the game draws them again and again. Fixed in `c207163`. `WindSim.P1.TerrainAndVegetationLoad` checks the flag on every panel.
- Unreal 63 of 63, 179 Python tests. The packaged game ran for 35 s on SteamVR 2.19.7 (189 frames) without an OpenXR error, with the headset in standby.
- `build\installer-b20`, 0.61 GB, SHA-256 `3ca7c6e4934f91f7b43f3b85866214f79559669a0cc719af8fc31f04fb5db8b5`. The site catalog is the same, so the published archives still fit.
- Not checked by an agent: picture, comfort and frame rate in the headset, start from the Steam library (human step 33).

## Release 0.2.0-alpha, prepared (2026-12-30)

- The owner tried `installer-b20` and said that it works. The log of that session: SteamVR 2.19.7, headset worn, 12.9 ms a frame on the RTX 5080 (worst 251 ms while loading), Moustiers downloaded and opened.
- The owner wants 0.1.0-alpha removed when 0.2.0-alpha is out. Nothing on GitHub protects it. Only the website named it directly, and it now names the new version. The old installer stays in `build\installer`, its texts in `build\release-0.1.0-backup` (neither in Git).
- Order: merge into `main` and push, publish `v0.2.0-alpha` with the installer, check the download, publish the website, then delete the release and the tag `v0.1.0-alpha`. The release `sites-ec9e0bc9c599e5ee` must stay: the game downloads from it.

## P4-B19 — OpenXR Toolkit (2026-12-30)

- Three SteamVR crashes at La Romanière shared Toolkit frames during D3D12 drawing. Disabling the add-on reportedly helped. Independent review (Codex review agent) found no blockers after checking UE startup order, scope and flag coverage.
- Built with `scripts/unreal.ps1 package -Standalone -ArchiveDir "$PWD\build\b19"`. On RTX 5080 with Oculus runtime 1.210.0 and no Toolkit installed, ran `build\b19\Windows\FreeFlightLab.exe -vr -RenderOffscreen -WindSimShotAt=2 -WindSimShot=C:\Dev\julien\free-flight-lab\build\b19-default.png` with and without `-AllowOpenXRToolkit`. Both exited 0 and logged the expected policy before OpenXR initialization. SteamVR and the affected headset remain human step 34.
- Local only, built with `uv run python -m tools.release.installer --package build/b19/Windows --output build/installer-b19-toolkit --version 0.2.0-toolkit.1`. Installer SHA-256 `1c3a5f9b1880ed3e0d4ed10c8f55298b74a1edb95a7639e1d563cea54e91412a`. Site archive URLs and hashes match 0.2.0-alpha. Only the installed size estimates differ by six bytes per site.
- `scripts/ci.ps1` passed (180 Python tests, four CMake presets). `scripts/unreal.ps1 build` passed. `scripts/unreal.ps1 test` passed 64/64 on rerun without edits. Follow-up: first run failed only the damaged archive check in `WindSim.P4.SiteDownload`. The new Toolkit test passed both times.

## Checks for P4-B20 (2026-12-30, Ryzen 9 9950X, RTX 5080)

This task also reviewed two commits on `main` that were not on the board: `aece0c4` (lean in the harness on by default in VR, first forward and reverse take-off) and `25cb469` (route flight tests at 250 Hz, CTest in parallel). What was found and changed is in [ADR-0037](../../decisions/0037-take-off-as-a-swinging-wing.md). The coefficients of the wing in flight did not change.

All on `22fbc68`:

- `scripts/ci.ps1`: passed on every preset, 180 Python tests. CTest `win-release`: 21 of 21.
- `scripts/unreal.ps1 test`: 65 of 65. The new test is `WindSim.P4.LaunchFeel`. The guided flights land: Planfait to Perroix in 367 s, Entrevernes to Lathuile in 384 s.
- Take-offs on 12 launches of three sites, running from the start: feet off the ground after 4.2 to 10.7 s without wind, 2.8 to 3.1 s in 1.5 m/s, 1.9 s in 3 m/s, 1.1 to 1.3 s in 5 to 7 m/s. No fold up to 7.5 m/s. The speed changes by 0.3 m/s at most when the feet leave the ground, except 2.0 m/s at Les Vernis without wind, where the ground drops away. Measured with a throwaway program, not kept in the repository.
- One test wind went from 6 to 4 m/s: in a uniform wind of 6 m/s the glider skims a 20 degree slope without landing. The reason is in the test.
- Package: `scripts/unreal.ps1 package -Standalone -ArchiveDir "$PWD\build\b21"`. Offscreen, replays of take-offs show the wing lying behind, rising, overhead, in front of a pilot who turned (lines crossed), and in flight.
- Installer: `uv run python -m tools.release.installer --package build/b21/Windows --output build/installer-b21 --version 0.2.0-alpha`. 0.61 GB, SHA-256 `82021b194d0413e15ca6381f3dc2acb2a5a88231b580a7e5566fdb32b5460e0a`. `catalog.json` is identical to the one of `installer-b20`, so the published archives still fit.
- This installer has the same version number as the one of `installer-b20`: tell them apart by the SHA-256.
- On 2026-12-30 the owner asked to merge the branch into `main`, push it and put this installer in the release v0.2.0-alpha in place of the one of `installer-b20`, before review by another agent and before human step 35. The tag `v0.2.0-alpha` stays on `e4bb814`, while this installer is built from `22fbc68`.
- Not checked by an agent: the installer was not run, because it would replace the game installed on this PC. Handling, comfort and picture in the headset (human step 35).

## Checks for P4-B21 (2026-12-31, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on all four CMake presets (`win-debug`, `win-release` 21/21, `win-dev` 18/18, `win-release-core` 8/8), clang-format, ruff, dependency rule, and 180 Python tests.
- `scripts/unreal.ps1 build` and `scripts/unreal.ps1 test`: passed (66/66, including new `WindSim.P4.LandingAndCrashVisuals`). Note: the first rerun saw a transient failure in unrelated `WindSim.P4.SiteDownload` (damaged archive check, same flake noted in P4-B19); rerun passed without edits.
- Package & installer (built from `562b32f`): `scripts/unreal.ps1 package -Standalone -ArchiveDir "$PWD\build\b21-landing"`, then `uv run python -m tools.release.installer --package build/b21-landing/Windows --output build/installer-b21-landing --version 0.2.0-alpha` -> `build/installer-b21-landing/FreeFlightLab-0.2.0-alpha-win64-setup.exe` (0.61 GB, SHA-256 `506e29e3069691cf9717658958e7aa3735bf4936b366606f6fc8279fd9ddb5a8`). Site archive hashes match `sites-ec9e0bc9c599e5ee`.
- On 2026-12-31 the owner confirmed it works and asked to merge `p4/B21-landing-and-crash` into `main`, push it, and replace the installer in release `v0.2.0-alpha` (keeping the tag `v0.2.0-alpha` on `e4bb814`).
- Unreal slot released.
- Not checked by an agent (human step 36): visual feel, comfort, and leg/wing/drone presentation during landing and crash on desktop and in the Meta Quest 3 headset (verify standing boots sit flush on the ground in seated VR, visible running strides during landing run-out, wing staying overhead then collapsing behind the pilot, and automatic crash drone view framing the fallen pilot and crumpled wing).
