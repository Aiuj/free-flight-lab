# ADR-0020: Site thermals, difficulty settings and routes

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P3T, with P3-A1 (wind library) |
| Scope | `libwindsim/world` wind and thermals, `libwindsim/sports/paragliding` routes, C API v0.9.0, `tools/{thermals,routes,igc,windninja}`, `WindSimUE` |
| Review date | P3T-D4, after flights by the owner and a local pilot |

## Context

The simulation had one thermal placed by the scenario and four generic ones. They did not come from the site, they never ended, and no route used them.

## Decision

**Files.** Both are JSON, schema 0, and stay with the site package.

| File | Layer | Holds, for each entry |
|---|---|---|
| `sites/<id>/thermal/thermals.json` | World, any air sport | Place, radius, median and strong core, top, months, hours, wind sectors, share of days it works, main or secondary, evidence (`observed`, flights, pilots) |
| `sites/<id>/sports/paragliding/routes.json` | Sport | Turnpoint cylinders from start to goal, level, distance, required glide, climbs needed |

**Two settings.** `predictability` chooses which thermals exist and when. `intensity` scales climb, sink, gusts, turbulence and rotors. The menu modes combine them:

| Menu | Predictability | Default intensity | Life of a main thermal |
|---|---|---|---|
| Stable | `steady` | light | No end, no change |
| Vivant | `living` | normal | 5–15 min |
| Engagé | `erratic` | strong | 2–8 min, one slot in four is quiet, 40 % have no cloud, plus extra triggers near known places |
| Aléatoire | `random` | normal | Drawn for the day |
| Libre | — | — | The former generic day, unchanged |

All durations and strengths are *estimates*.

**Determinism.** Every life is drawn when the wind is created, from streams keyed by the seed and the id of the source. A sample depends only on position and time. Removing one source leaves the others as they were. The same day number gives the same air.

**Strength is the core of the updraft,** not the climb of a pilot. The first terrain estimate (up to about 3 m/s) could not be climbed: the wing sinks and circles outside the core. The estimate is now 2.2 to 4.0 m/s, tuned so that an autopilot can finish the three routes of La Romanière. **This is a choice for playability, not a measurement.** Observed sources replace it when tracks arrive.

**Routes only read positions.** Following a route never changes the simulation or its replay hash. A start is counted when the pilot leaves the start cylinder or flies into it. A result keeps the route, mode, day number, weather, start and wing, and compares only with the same ones. Changing the air on the way makes the flight unranked.

**Wind library.** `directional_library` blends the two nearest solved directions of `wind/library.json`, so a wind that turns has no jump. It holds 17 WindNinja solves for La Romanière.

## Consequences

- Scenarios without the new keys keep their state hashes.
- C API v0.9.0 adds functions and changes none.
- Both files derive from IGN terrain and stay git-ignored with the rest of the site package. Without them the game uses generic thermals and offers no route.
- Without the terrain and tracks of a site, nobody can say its thermals are right. The menu and files say *estimate*.
- Airspace is not modelled. A route is not advice for real flying.

## Alternatives rejected

- **Hand-placed thermals.** Quick, but no evidence and no way to update them from flights.
- **Births and deaths decided while flying.** Harder to replay, and a sample would depend on earlier ones.
