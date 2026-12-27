# P3 Task Board

Live status of [P3 — Dynamic & Local Aerology](p3-dynamic-aerology.md).

**Status values:** `todo` · `in progress` · `review` · `done` · `blocked` · `pending evidence`
**By:** `A` agent · `A→O` agent prepares, owner performs or confirms · `O` owner

## Baseline & Stabilization

| ID | Task | By | Depends on | Status | Agent, date | Notes |
|---|---|---|---|---|---|---|
| **P3-0** | P3 plan, C API v0.5.0 dynamic aerology baseline, VR anti-nausea & photorealistic asset hooks | A | P2 engineering | review | Antigravity, 2026-12-21 | `994906a` + VR comfort pass (uncapped OpenXR `t.MaxFPS=0`, Forward Shading + 4x MSAA, `M_VrComfortTunnel`, seated eye stability), PBR micro-detail, `/Game/Assets/` drop-in hooks, [ADR-0012](../../decisions/0012-p3-aerology-vr-comfort-and-assets.md), [photorealistic-assets.md](../../setup/photorealistic-assets.md) |
| **P3-A1** | Directional wind library & seam-free interpolation | A | P3-0 | review | Claude, 2026-12-24 | `directional_library` wind blends the two nearest of 17 WindNinja solves without a jump (`tools.windninja.library`, scenario `romaniere-p3-wind-library`). [ADR-0020](../../decisions/0020-site-thermals-difficulty-and-routes.md) |
| **P3-A2** | Dynamic gust & wind-shift time series | A | P3-0 | review | Owner / Antigravity, 2026-12-21 | Implemented in `SyntheticSoaringWind` (`gusts_enabled`, `gust_factor`, `wind_direction_shift_deg`, `gust_cycle_s`), deterministic tests passing |
| **P3-A3** | Convective thermal lifecycle (spawn, rise, drift, decay) | A | P3-A2 | review | Claude, 2026-12-24 | Free mode keeps the timed rising parcels. The thermal modes add births, lives and ends per source (P3T-C2). Pilot calibration pending |
| **P3-A4** | Dryden / von Kármán background turbulence & surface layer | A | P3-A2 | review | Owner / Antigravity, 2026-12-21 | `deterministic_eddy_3d`, edge shear, lee wakes, terrain rotors, and 35 m AGL surface layer implemented (*estimate*) |
| **P3-B1** | Aerology visualization & per-effect toggles | A | P3-A3, P3-A4 | review | Claude, 2026-12-24 | Separate switches for thermals, gusts, turbulence and rotors on the aerology page. Columns follow the live strength. [Guide](../../setup/flight-handling.md#thermals-routes-and-effects-2026-12-24) |
| **P3-B2** | Visual cues: thermal cumulus & moving wind indicators | A | P3-A3 | review | Claude, 2026-12-24 | Windsocks at launch and landing follow the simulated wind. In the thermal modes a cumulus grows and fades with its thermal. The Libre mode keeps fixed clouds |
| **P3-C1** | P3 scenario presets (Calm morning, Dynamic spring, Strong ridge) | A | P3-A2..A4 | review | Claude, 2026-12-24 | `romaniere-p3-{calm-morning,spring-thermal,strong-ridge}.json` fly from the CLI and the menu. A test checks that both use the same wind. *Estimates* |
| **P3-D1** | Local pilot validation & synthetic vs IGC comparison | A→O | P3-B1, P3-C1 | pending evidence | owner, — | Awaits Quest 3 comfort/flight recheck and private IGC tracks (`P0-X2`) |
| **P3-flight-comfort-visuals** | Bounded handling, steadier view, body lean, smooth terrain, ground and foliage detail, skeletal pilot | A→O | P3-0 | review | Claude, 2026-12-22 | [flight notes and Quest 3 checklist](../../setup/flight-handling.md#handling-view-and-landscape-update-2026-12-22), [ADR-0013](../../decisions/0013-rge-alti-native-lattice.md) |
| **P3-lidar-metahuman** | LiDAR HD ground, measured plants, generated MetaHuman-bodied pilots | A→O | P3-flight-comfort-visuals | review | Claude, 2026-12-22 | [ADR-0014](../../decisions/0014-lidar-hd-terrain.md), [pilot notes](../../setup/photorealistic-assets.md#the-generated-metahuman-pilots) |
| **P3-canopy-dynamics** | Steep turns with a banked wing, big ears, B-stall, reserve, headset loss handling | A→O | P3-flight-comfort-visuals | review | Claude, 2026-12-23 | Command schema v2, C API v0.6.0. [ADR-0015](../../decisions/0015-coordinated-turns-and-descent-manoeuvres.md), [session loss report](../../reports/p3/quest-3-session-loss.md), [controls and checklist](../../setup/flight-handling.md#steep-turns-and-descent-manoeuvres-2026-12-23) |
| **P3-spiral-stall-spin** | Spiral dive, full stall and spin, high airborne start | A→O | P3-canopy-dynamics | review | Claude, 2026-12-23 | C API v0.7.0. [ADR-0016](../../decisions/0016-spiral-stall-and-spin.md), [controls and checklist](../../setup/flight-handling.md#spirals-stalls-and-spins-2026-12-23) |
| **P3-chase-view** | Chase view on desktop and in VR, one button for path and aerology | A→O | P3-spiral-stall-spin | review | Claude, 2026-12-23 | [Controls and checklist](../../setup/flight-handling.md#chase-view-and-flight-aids-2026-12-23), [ADR-0010 amendment](../../decisions/0010-p2-vr-comfort-input-and-tracking-loss.md) |
| **P3-canopy-shape** | Canopy with a real airfoil section, ballooned cells, open air intakes and published planform | A→O | P3-canopy-dynamics | review | Claude, 2026-12-23 | Visual only. [Shape, sources and checklist](../../setup/flight-handling.md#canopy-shape-2026-12-23) |
| **P3-vr-flight-menu** | Right B opens a flight menu instead of restarting | A→O | P3-chase-view | review | Claude, 2026-12-23 | [Controls and checklist](../../setup/flight-handling.md#flight-menu-in-the-headset-2026-12-23), [ADR-0010 amendment](../../decisions/0010-p2-vr-comfort-input-and-tracking-loss.md) |
| **P3-pilot-bank-ears-orbit** | Pilot and harness bank with the wing in VR, big ears on a button or on the risers, chase view orbit with the right stick | A→O | P3-chase-view, P3-canopy-dynamics | review | Claude, 2026-12-23 | Visual and input only, no change to the simulation. [Controls and checklist](../../setup/flight-handling.md#pilot-bank-ears-by-hand-and-chase-orbit-2026-12-23), [ADR-0010](../../decisions/0010-p2-vr-comfort-input-and-tracking-loss.md) and [ADR-0015](../../decisions/0015-coordinated-turns-and-descent-manoeuvres.md) amended |
| **P3-realism** | Wind gradient, thermal columns, lee rollers, engaged 360s, folded ears, landing run and crash, detailed harness and brake handles | A→O | P3-pilot-bank-ears-orbit | review | Claude, 2026-12-23 | Sport 0.5.0, C API v0.8.0. [ADR-0017](../../decisions/0017-surface-layer-columns-rotors-and-flight-end.md), [guide and checklist](../../setup/flight-handling.md#landing-thermals-lee-side-360s-and-crash-2026-12-23) |
| **P3-risers** | Detailed risers from the carabiner to the lines, with speed system, rear handle and brake pulley | A→O | P3-realism | review | Claude, 2026-12-23 | Visual only. [Guide and checklist](../../setup/flight-handling.md#checklist-for-risers-owner) |
| **P3-site-pipeline** | Any new site built with La Romaniere's level of detail; phase coverage documented | A→O | P3-lidar-metahuman | review | Claude, 2026-12-24 | One definition file and two commands build a site at full detail ([guide](../../setup/adding-a-site.md), [ADR-0018](../../decisions/0018-site-level-of-detail.md)). Phase coverage in design §9. Flying a new site is P4 work. Unreal slot released |

## Human Steps Pending (Owner)

1. **Quest 3 anti-nausea recheck:** Launch the repackaged build with `-vr -WindSimProfile=VrComfort72Hz -log` and verify whether uncapped OpenXR pacing, Forward Shading + 4x MSAA, `M_VrComfortTunnel`, and seated eye-height stability eliminate nausea.
2. **Optional photorealistic assets:** Import a MetaHuman pilot and Quixel Megascans Provence trees/rocks into `/Game/Assets/` following [docs/setup/photorealistic-assets.md](../../setup/photorealistic-assets.md).
3. **Commercial wing check:** Decide before any public release whether `catalog.json` should default back to `generic-en-b-p0` per `AGENTS.md §7`.
4. **P3-flight-comfort-visuals:** Fly the [Quest 3 checklist](../../setup/flight-handling.md#quest-3-checklist-owner). Then judge the LiDAR HD landscape and the generated pilots. A pilot with a face is optional and needs your Epic sign-in ([steps](../../setup/photorealistic-assets.md#your-own-metahuman-with-a-face-optional-owner)).
5. **P3-canopy-dynamics:** Fly the [steep turn and descent checklist](../../setup/flight-handling.md#checklist-owner), then work through the [headset link steps](../../reports/p3/quest-3-session-loss.md#steps-for-the-owner) one at a time.
6. **P3-spiral-stall-spin:** Choose the start **En hauteur** and fly the [spiral, stall and spin checklist](../../setup/flight-handling.md#checklist-for-spirals-stalls-and-spins-owner).
7. **P3-chase-view:** Fly the [chase view checklist](../../setup/flight-handling.md#checklist-for-the-chase-view-owner).
8. **P3-canopy-shape:** Fly the [canopy checklist](../../setup/flight-handling.md#checklist-for-the-canopy-owner).
8. **P3-vr-flight-menu:** Fly the [flight menu checklist](../../setup/flight-handling.md#checklist-for-the-flight-menu-owner).
9. **P3-pilot-bank-ears-orbit:** Fly the [bank, ears and orbit checklist](../../setup/flight-handling.md#checklist-for-bank-ears-and-orbit-owner).
10. **P3-realism:** Fly the [landing, air and crash checklist](../../setup/flight-handling.md#checklist-for-landing-air-and-crash-owner). Then check the [harness and handles](../../setup/flight-handling.md#checklist-for-harness-and-handles-owner).
11. **P3-risers:** Look at the risers in the headset with the [riser checklist](../../setup/flight-handling.md#checklist-for-risers-owner).

12. **P3-site-pipeline:** Review and merge. Before building another site, approve its IGN download in the [dependency register](../../dependencies.md#5-geospatial--site-data-sources), then do the [visual check](../../setup/adding-a-site.md#5-look-at-it-owner).
13. **P3-A1, A3, B1, B2, C1 and P3T:** Fly the [thermals, routes and effects checklist](../../setup/flight-handling.md#checklist-for-thermals-routes-and-effects-owner).

## Follow-ups

- The generic wing trims at about 8 m/s, below its own reference band. Tune its sheet as was done for the light EN-B 24 (ADR-0017).
- Lee rotors for WindNinja wind fields. Only the synthetic wind has them (ADR-0017).
- A single ear (one side only) needs a separate left and right command in the simulation and C API.
- Separate wing and pilot bodies (P7), for line twists, cravats and a spiral without sideslip.
- Sites (P4): runtime site selection (session, scenarios, vario map, HUD still name La Romanière), plant species and ground textures for Alpine sites, far terrain.
- Wing sizes S, M and L (P7) and task import (P8), both found missing in the comparison with another paragliding simulator.
