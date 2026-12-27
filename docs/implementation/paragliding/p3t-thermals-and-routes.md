# P3T — Site thermals, routes and difficulty modes

Stage plan inserted between **P3** and **P4** of the [general design](../../design/general-design.md#p3t--site-thermals-routes-and-difficulty-modes). Task board: [p3t-status.md](p3t-status.md). Drafted 2026-12-24. Agent tasks implemented on 2026-12-24 and in review. The table below shows the state before the stage.

## Goals

1. **Real thermals of a site:** where they usually start and how they look in 3D, derived from many recorded flights.
2. **Routes to fly:** from a short local loop to a cross-country, ranked by difficulty.
3. **Difficulty modes:** from steady and predictable to changing and demanding.

All derived values are *estimates* until checked against flights kept aside and by a local pilot.

## What already exists

| Need | Planned in | State |
|---|---|---|
| IGC import and site projection | §5.4, P0-E4/E5 | Built for single tracks (`tools/igc/`). Real tracks still missing (`P0-X2`) |
| Recorded path overlay | §5.4, P1 | Built |
| Thermal potential map from sun, slope and ground | §6.3 | Not built |
| Thermal columns, lean, cumulus | §6.3, P3, [ADR-0017](../../decisions/0017-surface-layer-columns-rotors-and-flight-end.md) | Built, but the sources are one placed by the scenario and four generic ones, not observed |
| Scenario presets | §6.6, P3-C1 | Four in-game presets |
| Guided first route | P4 | Not started |
| Waypoints, challenges, task import, IGC export | P8 | Not started |
| Folder for site thermals | §5.2 `thermal/` | Empty |

New in this stage: deriving thermals from tracks, deriving routes from tracks, and difficulty modes. The simplest part of P8 (turnpoints and completion) moves here.

## Where the tracks can come from

Checked 2026-12-24. This is not legal advice. **No scraping and no automated bulk download** without written permission.

| Source | What it offers | Reuse | Use here |
|---|---|---|---|
| Own, club and friends' tracks (Syride, XCTrack, instrument export) | Full IGC | With each pilot's written consent | First choice. Start now |
| [thermal.kk7.ch](https://thermal.kk7.ch/) | Thermal hotspots (CSV, GPX, CUP), probability maps, skyways, from about 3.9 million flights (site's figure) | CC BY-NC-SA 4.0: **non-commercial**, attribution, share alike. On-demand tiles only, no pre-fetching | Ready-made trigger points. Owner downloads the hotspots of the area by hand, after approval in the dependency register |
| [FFVL CFD](https://parapente.ffvl.fr/cfd) | IGC file on each declared flight page | Terms not read: the site refuses automated fetches | Ask the CFD team for the flights of the site |
| [XContest](https://www.xcontest.org/world/en/rules/) | Largest XC base, no public API found | The pages read state no licence for downloading or reuse | Ask info@xcontest.org |
| [WeGlide](https://docs.weglide.org/legal/api_terms_of_use.html) | API, mainly sailplanes | Database extraction restricted | Not useful for this stage |
| [DHV-XC](https://en.dhv-xc.de/info/nutzungsvereinbarung), Leonardo servers, Syride public pages | Tracks by site | No permission for third-party reuse found, or not read | Only with written permission |

**Privacy.** Another pilot's track is personal data. Tracks and anything that identifies a pilot stay in `%WINDSIM_PRIVATE%\tracks\<site>\`. The repository gets only aggregated results (a thermal or route backed by at least 5 flights of 3 pilots), and only when the source allows it.

**kk7 licence.** The project is to be open source with donations ([ADR-0019](../../decisions/0019-open-source-with-donations.md)). kk7 data is never committed or shipped. At most, a user loads hotspots they downloaded themselves.

**How much is needed.** A first thermal map for one site needs roughly 100 thermal flights spread over seasons and wind directions (*estimate*). kk7 states about 20 flights per 100 m square for its own maps. With only a few flights, report thermals as single observations, not as site behaviour.

## Method

### 1. Detect the climbs
From each IGC: circling segments (the ground track turns at least one full circle within 40 s) with a positive mean climb. Keep time, altitude and positions.

### 2. Estimate wind and air motion
The drift of successive circle centres gives the wind at that height. The air's climb is the pilot's climb plus the estimated sink of the wing in that turn (*estimate*, the wing is often unknown).

### 3. Rebuild the thermal in 3D
In 50 m altitude slices: centre, climb and radius, with the samples of all flights expressed relative to the drifting centre. Fit the column profile already used by the simulation (centre line, core strength, radius, base, top).

A track shows where pilots flew, not the edge of the thermal. The circle radius bounds the useful core. The outer sink ring stays modelled, not measured.

### 4. Find the trigger points
Follow each column down along its lean to the ground, then group the points of all flights. For each group: how often it works, median and strong climb, usual top, months, hours and wind directions.

### 5. Cross-check with the terrain
Compute a potential map from slope, sun exposure and LiDAR land cover. It explains the observed points and covers areas without flights.

### Known biases
Pilots record mostly good days. Thermals near popular launches are over-represented. Places nobody flies look empty. GPS altitude is noisy. Keep some days aside and measure how many of their climbs the model predicts.

## Site files

```
sites/<id>/thermal/thermals.json          # world layer, any air sport
  # per source: position, ground height, radius, strength p50/p90, top,
  # months, hours, wind sectors, flights and pilots count, confidence, provenance
sites/<id>/sports/paragliding/routes.json # sport overlay
  # per route: turnpoint cylinders, start, goal, level, distance, required glide,
  # climbs needed, reachable landings, wind sectors, provenance
```

The simulation reads the thermal file instead of its built-in sources. The file's hash is recorded with each flight. Thermal births and deaths come from the seeded streams and `t = tick × dt` (AGENTS.md §10).

## Difficulty modes

Two independent settings, so that a mode can be predictable but strong, or weak but erratic.

- **Predictability:** which thermals exist and when.
- **Intensity:** climb, sink ring, turbulence, gusts, rotors.

| Mode | Thermals | Air | Cues | For |
|---|---|---|---|---|
| **Stable** (routes) | The main observed ones, always on, same place and strength | Light steady wind, no gusts, turbulence or collapses | A cumulus on each | Learning the site and the routes |
| **Vivant** | Main ones pulse with 5–15 min lives, a few secondary ones, small position changes | Moderate gusts and turbulence | Cumulus grows and fades with the thermal | Normal flying |
| **Engagé** | Short lives, quiet spells, unpredictable extra triggers, strong cores and sink | Wind shifts, rotors, collapses | Some blue thermals without cloud | Experienced pilots |
| **Aléatoire** | Drawn from the site statistics for a chosen month, hour and wind | Intensity chosen by the player | As the chosen level | Replay value |

All durations and strengths are *estimates*. The same seed gives the same day, so a route result can be compared and replayed. A result records route, mode and seed.

## Routes

1. Group real flights by the climbs and turning places they share.
2. Turn frequent patterns into turnpoint cylinders, compatible with XCTrack tasks (P8 task import).
3. Rate each route from distance, climbs needed, required glide against the wing's glide with a margin, landing options in reach, headwind legs and terrain clearance.
4. Check each route automatically: every leg is reachable from the top of the previous climb with a landing option.

Levels: **1 Découverte** (ridge and return to landing), **2 Local** (one or two thermals), **3 Parcours** (small triangle), **4 Cross** (several climbs, out and return or away).

**Limit:** the detailed terrain is 5.2 km square. At La Romanière, levels 1–3 fit. A real cross needs the far terrain planned for P4. Airspace is not modelled: a route is not advice for real flying.

## Tasks

| ID | Task | By | Depends on | Size | Done when |
|---|---|---|---|---|---|
| **P3T-A1** | Approve the data sources, send the permission requests | O | — | S | Decision per source recorded in `docs/dependencies.md` |
| **P3T-A2** | Collect own and club tracks with consent | O | — | M | Tracks in `%WINDSIM_PRIVATE%\tracks\<site>\` |
| **P3T-A3** | Batch IGC import with quality report | A | P0-E4 | S | A folder imports with rejects explained; no private data in logs |
| **P3T-B1** | Climb detection and wind estimate | A | — | M | Recovers known wind and climbs from synthetic tracks |
| **P3T-B2** | 3D thermal rebuild, trigger grouping, `thermals.json` | A | P3T-B1 | M | Recovers known synthetic thermals; deterministic output |
| **P3T-B3** | Terrain potential map | A | — | M | Map for La Romanière from site data alone |
| **P3T-B4** | Prediction report on days kept aside | A→O | P3T-A2, P3T-B2 | S | Report states flights, coverage and misses |
| **P3T-C1** | Thermal sources from the site file in `libwindsim/world` | A | — | M | Scenario loads a thermal file; replay hashes match; old scenarios unchanged |
| **P3T-C2** | Life cycle and the two difficulty settings, menu presets | A | P3T-C1 | M | Four modes selectable; Stable never changes; same seed replays |
| **P3T-C3** | Cumulus follow the live thermals | A | P3T-C2 | S | Cloud appears, grows and fades with its source (closes part of P3-B2) |
| **P3T-D1** | Route format and difficulty rating | A | — | S | Hand-written routes load and get a level |
| **P3T-D2** | Route proposals from tracks and thermals | A | P3T-B2, P3T-D1 | M | At least one route per level 1–3 at La Romanière, reachability checked |
| **P3T-D3** | Route selection, turnpoints on the vario, completion | A | P3T-D1 | M | A tester finishes a route and sees the result |
| **P3T-D4** | Owner and local pilot flight check | A→O | P3T-C2, P3T-D2, P3T-D3 | M | Comments on thermal places, strength and route levels recorded |

**Can start without any third-party data:** A3, B1, B3, C1, C2, D1 and D3, using synthetic tracks, the terrain map and hand-placed thermals.

## Decisions to record

- Thermal and route file formats, and how the C API loads them: [ADR-0020](../../decisions/0020-site-thermals-difficulty-and-routes.md).
- Allowed data sources, aggregation threshold and what may be committed or shipped: [ADR-0021](../../decisions/0021-flight-track-sources-and-aggregation.md), proposed.
- Decided for now: open source with donations, not commercial ([ADR-0019](../../decisions/0019-open-source-with-donations.md)).

## Exit

At La Romanière: a thermal map with stated evidence, three routes of different levels, and four modes selectable in the packaged build. The prediction report and pilot comments are published, or the items stay *pending evidence*.
