# ADR-0035: the program is FreeFlightLab.exe, the Unreal project stays WindSimUE

- **Status:** in review
- **Date:** 2026-12-29
- **Task:** P4-B12 (owner request)

## Context

The simulator is called Free Flight Lab, but players still started `WindSimUE.exe`, the name of the Unreal project. The window title, the installer and the shortcuts already had the right name.

## Options

1. **Rename the Unreal project, its module and its folder.** Every map and generated asset refers to `/Script/WindSimUE`, about 90 files change, and the game would look for its settings and flights in a new folder.
2. **Rename only what people see.** Unreal names a program after its build target, not after its project.

## Decision

Option 2.

- The game target is `FreeFlightLab`. A package holds `FreeFlightLab.exe` and `WindSimUE\Binaries\Win64\FreeFlightLab.exe`.
- The project, the module, the editor target (`WindSimUEEditor`), the log file and the folder `WindSimUE` keep their name. `WindSimUE\Saved` keeps the settings, flights and feedback of a player across the update.
- `libwindsim`, `windsim.h`, `windsim-cli` and the `WINDSIM_*` variables keep their name: it is the name of the simulation library.
- Packaging and the installer remove the program under its old name. The installer also removes its old entry in the Meta Horizon Link library.

## Consequences

- A shortcut or taskbar pin that a person made by hand to `WindSimUE.exe` must be made again. The shortcuts of the installer are replaced.
- `scripts/link-card.ps1` must be run again for the development package: Link names an entry after the program.
- Reports and decisions written before this date keep the old name.
