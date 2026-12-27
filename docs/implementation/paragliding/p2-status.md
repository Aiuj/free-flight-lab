# P2 Task Board

Record of [P2 — Launch and PCVR at La Romanière](p2-launch-and-pcvr.md). Agents claim, update and hand over tasks here ([AGENTS.md §8](../../../AGENTS.md#8-development-process)). Keep each line short. Details go in commits, reports and decision records.

**Status values:** `todo` · `in progress` · `review` · `done` · `blocked` · `pending evidence`
**By:** `A` agent · `A→O` agent prepares, owner performs or confirms · `O` owner

## Prerequisites & Carry-Overs from P0 / P1

| ID | Item | By | Status | Notes |
|---|---|---|---|---|
| P1-exit | P1 closed with owner approval (`a756271`) | O | done | [P1 exit report](../../reports/p1/exit-report.md); wind/climb investigation and CLI alignment open P2 |
| P0-X1 | Local pilot meeting (launch patch confirmation & landmarks) | A→O | todo | Provisional launch at FFVL 1875 (`43.7021, 4.9854`); does not block P2 engineering |
| P0-X2 | Authorized private IGC tracks & consent in `%WINDSIM_PRIVATE%` | O | todo | Automated tests use synthetic fixtures only; private files never enter repo |
| Target-GPU | RTX 4070 / 5070 performance verification | O | pending evidence | Workstation has RTX 5080 (faster than target); target-class GPU sign-off remains open |

## Tasks

| ID | Task | By | Depends on | Status | Agent, date | Notes |
|---|---|---|---|---|---|---|
| **P2-D1** | P2 plan, status board, README & owner/pilot validation checklist | A | P1 exit | done | docs-qa, 2026-12-20 | Branch `p2/docs-qa`: `p2-launch-and-pcvr.md`, `p2-status.md`, `README.md`, `docs/reports/p2/owner-validation-checklist.md` |
| **P2-A1** | Wind & climb instrumentation investigation | A | P1 exit | done | sim-launch, 2026-12-20 | Findings recorded in [wind-investigation.md](../../reports/p2/wind-investigation.md): initial velocity seeding bug, `generic-en-b-p0` trim vs ridge speedup, and heading-dependent climb margin |
| **P2-A2** | Fix initial airspeed seeding & preserve P1 regression | A | P2-A1 | done | sim-launch, 2026-12-20 | `p2/sim-launch` (`23c0618`, verified PASS): `v_ground = v_air + local_wind`, Galilean invariance, P1 legacy regression (`+34.788 m`) preserved |
| **P2-A3** | Align `windsim-cli` scenario loader with C API / host | A | P2-A2 | done | sim-launch, 2026-12-20 | `p2/sim-launch` (`23c0618`, verified PASS): CLI `run`/`replay`/`verify` aligned with nested C API scenarios (`288.674 m` vs `254.676 m`, `+33.998 m`) |
| **P2-B1** | Launch & landing terrain contact verification | A | P2-A2 | done | sim-launch, 2026-12-20 | `p2/sim-launch` (`23c0618`, verified PASS): Launch 1875 `251.16 m` (`19.8°`) & Landing 1876 `109.76 m` (`5.1°`) via `world.terrain` |
| **P2-B2** | Simplified inflation, ground handling & launch/landing state machine | A | P2-B1 | done | sim-launch, 2026-12-20 | `p2/sim-launch` (`23c0618`, verified PASS): `ground_ready -> inflating -> ground_handling -> airborne -> landed -> reset`, abort, brake release & turn recovery |
| **P2-B3** | C API v0.3.0 & P2 launch-to-landing scenarios | A | P2-B2 | done | sim-launch, 2026-12-20 | `p2/sim-launch` (`23c0618`, verified PASS): `windsim.h` v0.3.0, `romaniere-p2-launch-to-landing.json`, `romaniere-p2-launch-synthetic.json` |
| **P2-B4** | C++ unit, integration, replay & sport-free tests (`scripts/ci.ps1`) | A | P2-B3 | done | sim-launch, 2026-12-20 | `p2/sim-launch` (`23c0618`, verified PASS): `./scripts/ci.ps1` PASS (dep check, 38/38 pytest, 43/43 clang-format, `win-debug` 7/7, `win-release` 6/6, `win-release-core` 6/6) |
| **P2-C1** | Quest 3 VR input, free-look isolation, tracking-loss & recentering | A | P1 exit | review | ue-vr, 2026-12-20 | `p2/ue-vr` (`4561b7c`): free-look isolated, `ApplyTrackingLossGuard` (`0.25 s` grace / `0.65/s` safe hold / HUD banner), recenter (`V`/Left `Y`), virtual toggle pull (`55 cm`) + haptics, stick + opt-in lean (`L`) |
| **P2-C2** | Comfort options, quality profiles (72/90 Hz/flat) & canopy/lines ground-to-air visuals | A | P2-C1 | review | ue-vr, 2026-12-20 | `p2/ue-vr` (`4561b7c`): vignette (`G`), horizon (`K`), seated (`B`), profiles (`VrComfort72Hz`/`VrQuality90Hz`/`FlatScreen`, no Lumen/RT), `UWindSimCanopyComponent` ground-to-air animation |
| **P2-C3** | Wire C API v0.3.0 launch-to-landing loop in `WindSimUE` | A | P2-B3, P2-C2 | review | ue-vr, 2026-12-20 | `p2/ue-vr` (`4561b7c`, merged `23c0618`): `ws_paragliding_command_v1_pack` & v0.3.0 telemetry wired, defaults to `romaniere-p2-launch-to-landing.json` |
| **P2-C4** | Unreal `WindSim.P2.*` automation tests & Win64 package | A | P2-C3 | review | ue-vr, 2026-12-20 | `p2/ue-vr` (`4561b7c`): `build` PASS, `test` 12/12 PASS, `package` PASS (`2m 09s`), RTX 5080 offscreen desktop CSV baseline (`1.615 ms` med / `2.200 ms` p99) |
| **P2-D2** | Wind investigation report & P2 decision records (ADR-0009, ADR-0010) | A | P2-A2, P2-B3, P2-C2 | review | docs-qa, 2026-12-20 | `p2/docs-qa`: [wind-investigation.md](../../reports/p2/wind-investigation.md), [ADR-0009](../../decisions/0009-p2-launch-inflation-and-capi-v03.md), [ADR-0010](../../decisions/0010-p2-vr-comfort-input-and-tracking-loss.md) |
| **P2-D3** | Independent verification (`p2/sim-launch`, `p2/ue-vr`, `p2/docs-qa`) | A | P2-B4, P2-C4, P2-D2 | in progress | verifier, 2026-12-20 | `p2/sim-launch` (`23c0618`) PASS; reviewing `p2/ue-vr` (`4561b7c`) and `p2/docs-qa` |
| **P2-D4** | Owner & 2–3 pilot desktop + Quest 3 validation & 72/90 Hz profiling | A→O | P2-D3 | pending evidence | owner, — | Human step: [owner-validation-checklist.md](../../reports/p2/owner-validation-checklist.md) |
| **P2-D4E** | Engineering follow-ups from owner feedback: practice approach, soaring field, harness and eye geometry | A | P2-D4 feedback | review | Claude, 2026-12-20 | Branch `p0/P2-D4-ridge-harness`. Built by Codex (`2b21eb9`, `03779b7`); Claude reviewed and fixed it in `9c306a2` ([ADR-0011](../../decisions/0011-p2-training-wind-fields-and-capi-v04.md)). CI, 15 Unreal tests and package passed. Unreal slot released. **Needs review by a non-Claude agent** of `9c306a2`, then headset checks |
| **P2-B5** | Build fixes: guard Ninja header tracking, build `win-dev` in CI and before Unreal | A | — | review | Claude, 2026-12-20 | Branch `p0/P2-B5-build-deps`. `scripts/build-deps.ps1` reconfigures a preset whose cached include-note prefix no longer matches the compiler, and CI fails if Ninja records no headers. CI covers `win-dev`; `unreal.ps1 build`/`package` build the linked preset first. CI and Unreal build passed |
| **P2-D5** | P2 exit report & P3 re-estimate | A→O | P2-D3 | review | docs-qa, 2026-12-20 | `p2/docs-qa`: [exit-report.md](../../reports/p2/exit-report.md) populated with agent evidence; all human/headset/pilot/target-GPU checks remain `pending evidence` |
| **P2-D6** | Cockpit vario, articulated pilot, equipment library, VR anti-nausea & asset hooks | A | P2-D4 feedback | review | Owner + Antigravity, 2026-12-21 | `77bccca`, `7cf325a`, `994906a` + VR comfort pass ([ADR-0012](../../decisions/0012-p3-aerology-vr-comfort-and-assets.md)): uncapped OpenXR pacing, Forward Shading + 4x MSAA, `M_VrComfortTunnel`, seated eye stability, PBR fabric detail, and `/Game/Assets/` photorealistic drop-in hooks |

## Human Steps Pending (Owner)

1. **Desktop & Quest 3 flight validation + 72/90 Hz profiling (P2-D4)**: Run the packaged Win64 build following [owner-validation-checklist.md](../../reports/p2/owner-validation-checklist.md) on desktop and Quest 3 over Link, and collect feedback from 2–3 pilots.
2. **Target-class GPU confirmation (RTX 4070 / 5070)**: Measure 72 Hz and 90 Hz profiles on an RTX 4070/5070-class GPU before signing off on design §8 performance targets.
3. **Separate P0 evidence (P0-X1 / P0-X2)**: Confirm Barres Rouges launch patch with local pilot and collect authorized private IGC tracks + consent in `%WINDSIM_PRIVATE%`.

## Follow-Ups Noticed During P2

- **P2-D4 history.** Codex built `2b21eb9` (practice approach, VR stabilization) and `03779b7` (soaring field, harness geometry). Both were reviewed by "Codex reviewer", which does not meet [AGENTS.md §8.4](../../../AGENTS.md#84-review-and-merge). Claude's review of 2026-12-20 found 11 issues, fixed in `9c306a2` (see P2-D4E and the [exit report](../../reports/p2/exit-report.md)).
- **Incremental C++ builds missed header changes** (fixed in P2-B5). CMake caches the localized `/showIncludes` prefix when a folder is first configured. After the compiler output changed (MSVC 14.52 here), the old folders kept a prefix that no longer matched, so Ninja recorded no headers and `windsim.h` edits did not rebuild `test_capi_c.c`. English compiler messages (`VSLANG=1033`) are not an option: only the French resources (1036) are installed.
- **`ci.ps1` did not build `win-dev`** (fixed in P2-B5), the library Unreal Development and Editor builds link.
- **Laid-out wing does not follow the slope** before inflation. It floats about 0.75 m above the terrain at mid-span. Conform the ground layout to the terrain under the canopy.
- **Thermal has no surface layer.** Below its reference altitude the synthetic thermal keeps full strength to the ground (ADR-0011). Revisit with pilot feedback in P3.
- **`.vscode/launch.json`** has uncommitted local changes (`node-terminal` instead of the C++ debugger). Left out of the P2-D4 commits on purpose.
