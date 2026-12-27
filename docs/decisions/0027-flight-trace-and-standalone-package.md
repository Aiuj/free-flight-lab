# ADR-0027: Flight trace, replay and the package for testers

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-B3, P4-B4) |
| Scope | `WindSimFlightTrace`, `WindSimGuide`, `WindSimFeedback`, `windsim-cli trace`, `tools/release`, `scripts/unreal.ps1 package -Standalone` |
| Review date | After the first external tester |

## Context

A tester far away has to fly without help and send back something we can study. The packaged game also read its sites from the repository.

## Decision

**Trace**

1. One text file per flight, one JSON object per line: the scenario, each change of wind, each change of the controls in the exact bytes the simulation received, a sample with position and state hash every second, and the end. About 5 KB per second of flight.
2. Replay feeds the same inputs to the simulation and compares every hash. The game shows it, and `windsim-cli trace` does it without Unreal. It proves the same flight, not a similar one.
3. A video or recorded positions were rejected: they show what happened, but nothing can be measured or tried again.
4. The game keeps the 20 newest traces in `Saved/WindSim/traces`. Paths are written as `$ROOT/`. A trace holds no name of a person or computer. It is never sent by the game.
5. A trace only replays with the same site data and simulation. After a change of either, the hashes differ, and the replay says so.

**Guided flight.** The guide reads the state of the flight and says the next action, from inflation to a stopped wing. It never touches the controls. An automated pilot that only follows its words lands softly at Perroix, La Romanière and Lathuile. From Forclaz and the Semnoz it says that the landing is out of reach by a glide.

**Package**

1. `package -Standalone` builds a separate game with La Romanière and Planfait only, and puts beside it the files the game reads. `tools/release/stage.py` lists them and refuses a package with a missing file.
2. It stays a Development build, because logs and the replay on the command line are needed in an alpha.
3. The C++ runtime is copied beside the game, so the tester installs nothing.
4. Its only wing is `generic-en-b-24`: the same physics numbers as the owner's reference wing, without its name or colours ([ADR-0019](0019-open-source-with-donations.md)). The owner's own game is unchanged.
5. Staging stops if a text file or a name holds the commercial name, a flight track, the private folder or a path of this machine. It checks the files it adds, not the inside of the game.
6. Before archiving, the script refuses a used game folder or an unrecognized package. Reuse requires the `windsim-standalone` marker and unchanged managed files. For an older build or a folder with `Saved`, choose a fresh destination, for example `./scripts/unreal.ps1 package -Standalone -ArchiveDir build\alpha2`. Distribute its `Windows` folder only after the command succeeds. Staging validates the candidate data and scenarios before replacing files and setting `complete` to true.

## Consequences

- The reference wing has had a generic name and its own livery since 2026-12-27 ([ADR-0019](0019-open-source-with-donations.md), items 2 and 2b). The package now offers it too, beside `generic-en-b-24`, which stays its default.
- The game is not signed, so Windows shows a warning at the first start.

## Reproduce

```powershell
./scripts/unreal.ps1 package -Standalone
uv run pytest tests/test_release_stage.py tests/test_cli_trace.py
build/win-dev/apps/windsim-cli/windsim-cli.exe trace --file <trace.jsonl>
```
