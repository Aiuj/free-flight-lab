# Paragliding — Implementation Plans

Implementation plans for Phase 1 (paragliding) of the [general design](../../design/general-design.md). Each stage of §9 gets its own plan when the previous stage's exit review revises the estimates.

| Stage | Plan | Status |
|---|---|---|
| P0 — Prove the inputs at La Romanière | [p0-prove-the-inputs.md](p0-prove-the-inputs.md) · [task board](p0-status.md) | Engineering complete; pilot meeting (`X1`) & IGC (`X2`) open |
| P1 — First desktop flight at La Romanière | [p1-first-desktop-flight.md](p1-first-desktop-flight.md) · [task board](p1-status.md) · [exit report](../../reports/p1/exit-report.md) | Closed, 2026-12-20 |
| P2 — Launch and PCVR at La Romanière | [p2-launch-and-pcvr.md](p2-launch-and-pcvr.md) · [task board](p2-status.md) · [validation checklist](../../reports/p2/owner-validation-checklist.md) · [exit report](../../reports/p2/exit-report.md) | Engineering complete; pending owner/pilot VR comfort sign-off |
| P3 — Validate local aerology | [p3-dynamic-aerology.md](p3-dynamic-aerology.md) · [task board](p3-status.md) | Agent tasks in review. Pilot validation and flight-day comparison open |
| P3T — Site thermals, routes and difficulty | [p3t-thermals-and-routes.md](p3t-thermals-and-routes.md) · [task board](p3t-status.md) | Agent tasks in review. Real tracks, permissions and the pilot check are with the owner |
| P4 — Planfait / Annecy alpha | [p4-planfait-annecy.md](p4-planfait-annecy.md) · [task board](p4-status.md) | **Current stage.** Both workstreams built and in review. Waits for the first external tester, consented tracks and a local pilot. [Next step](p4-status.md#next-step) |
| P5 — Paragliding release | — | Not started |

What each phase covers and lacks: [general design §9, Progress](../../design/general-design.md#progress).

## Conventions for all stage plans

- **Execution**: AI coding agents do the development under one human owner, following [AGENTS.md](../../../AGENTS.md). Each task names its executor: `A` agent, `A→O` agent prepares and the owner performs or confirms, `O` owner.
- **Task IDs** are `<stage>-<workstream letter><number>`, for example `P0-B4`. Commits, branches, reports and the stage's task board refer to these IDs.
- **Sizes** describe agent effort: S (about one session), M (two or three), L (four or more). Calendar time depends mostly on owner review and external items, listed in each plan. Each exit report measures agent sessions, elapsed time and owner hours to improve the next plan.
- **Status labels** at a stage exit are *pass*, *fail* or *pending evidence*. A milestone can be published with an item *pending evidence* if the gap is stated (§9, Phase 1 introduction).
- **Decision records** go in `docs/decisions/NNNN-title.md` (context, options, measurement, decision, review date). Each plan lists the decisions it must produce.
- **Reports** produced by a stage go in `docs/reports/<stage>/`. A report states the build, hardware, inputs and the command that reproduces it.
- **Private data** (original IGC tracks, pilot identity, notes) never enters the repository (§5.4). Only synthetic fixtures and authorized derived results are committed.
