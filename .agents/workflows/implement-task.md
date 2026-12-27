---
description: Implement one task from the current stage plan, following AGENTS.md
---

1. Read `AGENTS.md`, then the status file of the current stage (`docs/implementation/paragliding/p4-status.md`). Pick the task the user named, or the first `todo` task whose dependencies are `done`.
2. Claim it in the status file: `in progress`, your agent name and the date.
3. Read the task in the stage plan (`docs/implementation/paragliding/p4-planfait-annecy.md`) and the design sections it cites. Ask the user if anything is unclear or contradictory.
4. Create the branch or worktree `<stage>/<task-id>-<short-name>`.
5. Write the tests from the task's "done when" column first, then the implementation.
6. Run `scripts/ci.ps1` and fix the failures.
7. Commit with a message starting with the task ID. Write any reports or decision records the task produces.
8. Set the task to `review` in the status file with a one-line summary, the human steps, and the follow-ups. Report the results to the user faithfully, including anything not verified.
