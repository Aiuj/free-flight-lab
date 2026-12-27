# ADR-0007: Local CI Only

| Field | Value |
|---|---|
| Status | Accepted (owner decision, 2026-12-19) |
| Date | 2026-12-19 |
| Task | P0-X4 ([p0-prove-the-inputs.md](../implementation/paragliding/p0-prove-the-inputs.md) §2.4, §10, §13 question 3), P0-A4 |
| Design reference | [general-design.md](../design/general-design.md) §3.3 (Build / CI), §8 item 5 |

---

## 1. Context

The design names a local CI script on the workstation as the CI, with a hosted Windows runner as an option. A hosted runner would need the code pushed to a remote service and a Windows image with Visual Studio 2026 (MSVC 14.50.35723 or later), the Windows SDK 10.0.22621 and, for Unreal jobs, UE 5.8.4. That image would be large and slow to set up. The P0 plan asks the owner to choose (X4).

## 2. Decision

CI stays **local only**. `scripts/ci.ps1`, run on the development workstation (Windows 11 Pro, AMD Ryzen 9 9950X, 32 GB RAM, RTX 5080), is the CI for P0 and until this record is superseded.

- No hosted runner is set up, and no workflow files (`.github/workflows/` or similar) are added or enabled.
- AGENTS.md §8.3 is unchanged: an agent runs `scripts/ci.ps1` and gets a passing result before it reports a task as done, and the result goes in its report.
- Pushes to the owner's Git remote stay an owner action (AGENTS.md §7, §8.4). Having a remote does not mean that hosted CI runs on it.

## 3. Consequences

- No CI runs independently of this machine. The evidence for a passing CI is an agent's report of a local run, and the cross-agent review (AGENTS.md §8.4) checks it.
- No source code or build artefacts go to a CI provider. This fits AGENTS.md §7.
- The Unreal build, test and package steps (`scripts/unreal.ps1`) also run only here. The one-agent-at-a-time rule for Unreal (AGENTS.md §6) still applies.
- Performance regression limits on a dedicated runner (design §8 item 5) are not covered by this decision. Revisit before P2, when a target-class GPU (RTX 4070/5070) is needed.

## 4. Revisit when

- More than one person contributes, or the owner wants checks on pull requests that run without this machine.
- A target-class GPU runner is needed for performance sign-off (before P2).
