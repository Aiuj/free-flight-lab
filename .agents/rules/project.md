---
trigger: always_on
---

# Project rules

Read and follow `AGENTS.md` at the repository root before starting any task in this workspace. It is the single source of truth for the machine setup (Windows, Unreal Engine 5.8, RTX 5080, Python through uv), the development process, privacy rules and the definition of done. If anything here seems to conflict with `AGENTS.md`, `AGENTS.md` wins.

Key reminders:
- Run Python only through `uv run`. Never use bare `python` or `pip`.
- Build and test only through the `scripts/*.ps1` entry points, and run `scripts/ci.ps1` before reporting a task as done.
- Claim and update tasks in the status file of the current stage, `docs/implementation/paragliding/p4-status.md`.
- Never copy anything from `%WINDSIM_PRIVATE%` into the repository. Never push, upload or merge without the owner's approval.
