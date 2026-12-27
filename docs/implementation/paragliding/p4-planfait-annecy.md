# P4 — Planfait / Annecy and external alpha

Plan for stage P4 of the [general design](../../design/general-design.md#p4--planfait--annecy-and-external-paragliding-alpha-68-weeks). Workstream A was asked for by the owner on 2026-12-24. Workstream B is built and waits for a review, consented tracks and an external tester. Progress: [task board](p4-status.md).

## Goal

Fly Planfait to Perroix, and the tour of Lake Annecy, in the packaged game, then switch to La Romanière.

## Workstream A — The site and the tour of the lake

| ID | Task | By | Size | Done when |
|---|---|---|---|---|
| P4-A1 | Launches, landings, rules and usual tour, from public sources | A→O | S | Each position has a source. A local pilot confirms them |
| P4-A2 | Site data: detailed square, far area, horizon, lake | A | L | Detail check passes and `tests/test_far_area.py` passes |
| P4-A3 | Vegetation of the northern Alps | A | M | Species follow forest type and height. The owner finds it believable |
| P4-A4 | Thermals and routes, with the tour of the lake | A | M | An autopilot finishes every route in Stable mode |
| P4-A5 | Large terrain, lake and streamed forest in Unreal | A | L | The level is generated and the tests pass |
| P4-A6 | Site choice, launches, map and scenarios | A | M | Both sites can be opened from the start menu |
| P4-A7 | Owner and local pilot check | A→O | S | [Checklist](../../setup/flight-handling.md#checklist-for-planfait-and-the-lake-owner) filled in |
| P4-A9 | Moustiers and Aiguines, over the Verdon gorge (owner request, 2026-12-24) | A→O | L | Detail check passes, an autopilot finishes every route in Stable mode, both levels open. The owner fills in the [checklist](../../setup/flight-handling.md#checklist-for-the-verdon-owner) |

## Workstream B — External alpha

| ID | Task | By | Done when |
|---|---|---|---|
| P4-B1 | Terrain wind library and lake breeze for Annecy ([ADR-0026](../../decisions/0026-lake-and-slope-breeze.md)) | A | Both scenarios fly and old scenarios keep their hashes |
| P4-B2 | Comparison with local tracks (needs consented tracks) | A→O | `tools.analysis.compare_tracks` has run on flights of days kept aside |
| P4-B3 | Guided first route, feedback form and diagnostic trace ([ADR-0027](../../decisions/0027-flight-trace-and-standalone-package.md)) | A | A pilot that follows only the guide lands at Perroix, and the trace replays with equal hashes |
| P4-B4 | Package for a machine without the repository, and external tester (same ADR) | A→O | The tester finishes [the trial](../../../tools/release/files/LISEZ-MOI.txt) without help or network |

### Comparison with real flights (P4-B2)

Put consented IGC files in `%WINDSIM_PRIVATE%\tracks\annecy-planfait\<pilot>\`, then:

```powershell
uv run python -m tools.thermals.build --site annecy-planfait
uv run python -m tools.analysis.compare_tracks --site annecy-planfait --traces <folder with game traces>
```

The result goes to `%WINDSIM_PRIVATE%\reports`. It gives the share of time near the relief, the height change per pass, the climb rate, and the share of climbs that start within 200 m of a thermal of the game beside what luck alone gives. One flying day in four is kept aside and only those count. The 90 % interval draws whole days, and needs three days kept aside, so about twelve flying days in all. Simulated flights with the same day seed count as one day. A metric has no interval if any contributing simulated day is unknown. Tracks show neither the polar, nor the inputs of the pilot, nor the exact wind.

## Places

Positions are *estimates* until a local pilot confirms them. Heights are measured by LiDAR HD at those positions.

| Place | Height | Use | Source |
|---|---|---|---|
| Planfait | 950 m (FFVL lists 916 m) | Launch, west (260°) | FFVL 1175 |
| Col de la Forclaz | 1280 m (listed 1240 and 1266 m) | Launch, west to north-west (285°) | [2012 pilot map](https://www.xcmag.com/wp-content/uploads/2012/02/Paragliding-Map-Of-Annecy-2012.pdf) |
| Semnoz, Viuz-la-Chiésaz side | 1486 m (listed 1480 m) | Launch, west (270°) | Same map |
| Entrevernes | 851 m | Launch, east (110°) | Same map |
| Perroix | 553 m | Main landing | FFVL 1157 |
| Doussard | 467 m | Landing | 2012 pilot map |
| Lathuile | 492 m | Landing | 2012 pilot map |

The order of the tour follows published descriptions: [Cross Country](https://xcmag.com/?p=37745), [Annecy Mini-Voiles](https://annecyminivoiles.com/cross-parapente/), [Rock the Outdoor](https://paragliding.rocktheoutdoor.com/cross-parapente/tuto-du-petit-tour-du-lac-annecy/).

### Verdon (P4-A9)

| Place | Height | Use | Source |
|---|---|---|---|
| Montdenier | 1403 m (listed 1450 m) | Launch, west (265°) | FFVL 1208 |
| Courchon | 918 m | Launch, south-west (245°) | FFVL 1206 |
| Aiguines, Le Puits | 1093 m | Launch, south-west (230°) | FFVL 1638 |
| Aiguines, Les Vernis | 1009 m | Main launch of Aiguines, west (250°), on the crest above the Verdon | FFVL 13699. BD TOPO lists the *Crête des Vernis* launch 3 m away |
| Reine Jeanne | 529 m | Main landing at Moustiers | Free-flight guide |
| Vincel | 976 m | Landing near Montdenier | Free-flight guide |
| Galetas | 481 m | Main landing at Aiguines | FFVL 5179 |

Links are in the [dependency register](../../dependencies.md). Positions were moved to the bare launch areas visible in the IGN photo.

### Entrance of the gorge (P4-A15)

The lake used to stop at the bridge. Behind it the river was only a photo on the ground, and the bridge and the campsite were missing.

| Item | Source | Estimate |
|---|---|---|
| Water of the lake inside the gorge, about 3 km | BD TOPO river outline, where LiDAR HD is less than 0.5 m above the lake | |
| Pont du Galetas | BD TOPO line, road at 489 m | Width, thickness, two piers |
| Campsite *le Galetas* | BD TOPO outline | Every tent, caravan and mobile home |

These are visual only. A wing flies through the bridge and the tents. `uv run python -m tools.site_pipeline.far --site <id>` redoes them without a full build.

### Launch directions (P4-A14)

Each launch runs into its own wind, inside the published wind sector and down the slope measured in LiDAR HD. `uv run python -m tools.site_pipeline.places --site <id> --check-only` and `tests/test_launch_winds.py` check it.

| Launch | Published winds | Slope goes down to | Before: run / wind | Now, both |
|---|---|---|---|---|
| Planfait | W ([map](https://www.xcmag.com/wp-content/uploads/2012/02/Paragliding-Map-Of-Annecy-2012.pdf), [Barbules](https://barbules.fr/index.php/Site:Annecy)) | 251° | 270° / 290° | 260° |
| Forclaz | W, WNW, NW (same) | 282° | 270° / 270° | 285° |
| Semnoz | W, SW and NW ideal ([Bauges Parapente](https://www.bauges-parapente.com/parapente-semnoz/)) | 279° | 270° / 270°, on an east slope | 270° |
| Entrevernes | E, morning only (map, Barbules) | 113° | 90° / 90° | 110° |
| Montdenier | S, SW, W, NW ([guide](https://www.moustiers.fr/wp-content/uploads/2025/06/vol-libre-04-fr.pdf)) | 269° | 250° / 250° | 265° |
| Courchon | S, SW, W, NW (guide) | 256° | 240° / 235° | 245° |
| Le Puits | S, SW, W, dangerous in crosswind ([site page](http://thermo1223.free.fr/sitesdevol_aiguines.htm?page=sitesdevol_aiguines)) | 229° | 230° / 240° | 230° |
| Les Vernis | W, NW (site page) | 234° | 270° / 280° | 250° |
| La Romanière | S, SW ([Syride](https://www.syride.com/fr/sites/Romani%C3%A8re_Barres_Rouges), from FFVL) | 200° | 171.5° / 180° | unchanged |

Three launches at Annecy moved to the bare launch areas of the IGN photo. Semnoz used the hang-glider point of the 2012 map, whose coordinates fall in trees on the east side. It is now the official paraglider launch. Forclaz stood by the road, 130 m from the launch mat, and Entrevernes in the bushes, 40 m from its clearing.

## Not modelled

- **Landing for the Semnoz.** Its usual landings, Viuz-la-Chiésaz and Gruffy, lie 250 and 620 m west of the site area.

- **Airspace.** Annecy airport's control zone and the height limits over the Bout-du-Lac and Bauges reserves exist in reality. The game does not enforce them, and its routes are not advice for real flying.
- **Rules of the Verdon.** Airspace, the nature reserve and local site rules were not checked.
- Valley winds. The lake breeze is an option and an *estimate* (P4-B1).
- Buildings, cables and other pilots.
