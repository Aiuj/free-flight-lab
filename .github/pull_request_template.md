## Linked Issue

Closes #<!-- Issue number (required: see CONTRIBUTING.md issue-first policy) -->

## Summary

<!-- What changed and why? Keep it brief. -->

## Type of change

- [ ] Data / docs (`docs/`, `equipment/`, `scenarios/`, site definition)
- [ ] Python tools (`tools/`)
- [ ] Simulation core (`libwindsim/` or `apps/`)
- [ ] Unreal host (`unreal/WindSimUE/`)

## Checklist

- [ ] This PR corresponds to an approved issue (or is a small typo/doc fix).
- [ ] No private IGC tracks, pilot identities, or personal data are included.
- [ ] No commercial wing names or unlicensed third-party data/assets are included.
- [ ] No Unreal build outputs (`Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/`) are committed.
- [ ] Checks run locally:
  - [ ] `uv run ruff check` & `uv run pytest` (if Python touched)
  - [ ] `.\scripts\ci.ps1` (if C++ / core / Unreal touched)
- [ ] Any unvalidated physics or weather value is marked as *estimate*.
