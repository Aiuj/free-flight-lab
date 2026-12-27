# P3T Task Board

Live status of [P3T — Site thermals, routes and difficulty modes](p3t-thermals-and-routes.md). Keep each line short.

**Status values:** `todo` · `in progress` · `review` · `done` · `blocked` · `pending evidence`

| ID | Task | By | Status | Agent, date | Notes |
|---|---|---|---|---|---|
| P3T-A1 | Data sources and permissions | O | todo | | [Request text](p3t-owner-handover.md#1-permission-request) ready |
| P3T-A2 | Own and club tracks with consent | O | todo | | Also serves `P0-X2`. [Consent text](p3t-owner-handover.md#2-consent-of-a-pilot) ready |
| P3T-A3 | Batch IGC import | A | review | Claude, 2026-12-24 | `tools.igc.batch`: imports a folder, explains rejects, prints counts only. Synthetic tracks only so far |
| P3T-B1 | Climb detection and wind estimate | A | review | Claude, 2026-12-24 | Recovers known wind and climbs from synthetic flights |
| P3T-B2 | 3D thermals and trigger points | A | review | Claude, 2026-12-24 | `tools.thermals.build`: recovers known synthetic thermals, same output each time. The 5 flights and 3 pilots rule is applied ([ADR-0021](../../decisions/0021-flight-track-sources-and-aggregation.md)) |
| P3T-B3 | Terrain potential map | A | review | Claude, 2026-12-24 | 14 terrain sources for La Romanière from sun, slope and land cover (*estimate*, no flight confirms them) |
| P3T-B4 | Prediction report | A→O | pending evidence | Claude, 2026-12-24 | Report tool ready and tested on synthetic flights. **No real report: no track is available** (P3T-A2) |
| P3T-C1 | Thermal sources from the site file | A | review | Claude, 2026-12-24 | [ADR-0020](../../decisions/0020-site-thermals-difficulty-and-routes.md). Old scenarios keep their hashes |
| P3T-C2 | Life cycle and difficulty modes | A | review | Claude, 2026-12-24 | Four modes plus the former Libre. Stable never changes, the same day number replays |
| P3T-C3 | Cumulus follow thermals | A | review | Claude, 2026-12-24 | Cumulus appear, grow and fade with their thermal, checked against the simulation |
| P3T-D1 | Route format and rating | A | review | Claude, 2026-12-24 | Routes load and get a level (`tools.routes`) |
| P3T-D2 | Route proposals | A | review | Claude, 2026-12-24 | Three routes, levels 1 to 3 (0.7, 2.7 and 5.7 km). An autopilot finishes each in Stable mode (134, 1266 and 2244 s). Thermal strength was raised for that (see human step 5) |
| P3T-D3 | Routes in game | A | review | Claude, 2026-12-24 | Selection in the menu, cylinders, vario page, time and best time. [Guide](../../setup/flight-handling.md#thermals-routes-and-effects-2026-12-24). A person still has to finish one |
| P3T-D4 | Owner and pilot check | A→O | pending evidence | Prepared by Claude, 2026-12-24 | **Flight validated by the owner, 2026-12-24** (overall statement, no detail per check). Local pilot comments still missing. [Checklist](../../setup/flight-handling.md#checklist-for-thermals-routes-and-effects-owner) |

## Checks (2026-12-24, Ryzen 9 9950X, RTX 5080)

- `scripts/ci.ps1`: passed on every preset, including the build without paragliding.
- `scripts/unreal.ps1 test`: 34 of 34.
- `scripts/unreal.ps1 package`: built. It starts offscreen, loads the site thermals and routes, and shows them.
- Not checked by an agent: headset, comfort, handling, frame rate in VR and a route finished by a person.
- Unreal slot released.

## Human Steps Pending (Owner)

1. Approve the stage and its place before P4.
2. Decide on each data source ([table](p3t-thermals-and-routes.md#where-the-tracks-can-come-from)). The game is to be open source with donations ([ADR-0019](../../decisions/0019-open-source-with-donations.md)).
3. Export your own flights and ask club pilots for theirs, with written consent. Put them in `%WINDSIM_PRIVATE%\tracks\romaniere-barres-rouges\`.
4. Ask the FFVL CFD team and XContest for permission to use the flights of the site ([text](p3t-owner-handover.md#1-permission-request)).
5. Judge the thermal strengths. The first terrain estimate was too weak to climb, so the cores were raised to 2.2–4.0 m/s to make the routes possible. This is a choice for playability, not a measurement.
6. Fly the [checklist](../../setup/flight-handling.md#checklist-for-thermals-routes-and-effects-owner) with a local pilot and note the comments on thermal places, strengths and route levels (P3T-D4). The owner validated their own flight on 2026-12-24.
7. When tracks arrive, run the [track steps](p3t-owner-handover.md#3-when-tracks-arrive).
