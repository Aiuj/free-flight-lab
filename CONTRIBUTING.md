# Contributing to Free Flight Lab

Thank you for your interest in Free Flight Lab! This project is developed by a
**single human maintainer** with the help of AI coding agents, so review time is
limited. These guidelines help us welcome feedback from as many pilots as
possible while keeping pull request review manageable.

**You only want to fly?** You are in the wrong place: read the
[player guide](docs/player-guide.md).

Free Flight Lab is a simulator with an educational purpose. Never present its
sites, air or wing as reliable for real flying ([disclaimer](DISCLAIMER.md)).

> The repository is private and has no public release yet. Until then, issues
> and pull requests are open to invited people only.

## Issue-first policy (please read before opening a PR)

- **Please open an issue and wait for approval before starting a PR.**
- Unsolicited PRs—especially large changes to `libwindsim/` or `unreal/`—may be
  closed politely or sit unreviewed for a long time.
- Reviews happen in batches when the maintainer has time.

## Three ways to contribute (easiest first)

### 1. Pilots & testers (zero code — highest impact right now)
- Get the game folder and follow the [player guide](docs/player-guide.md) (no
  compiler or Unreal Engine required).
- File a **Flight Feel / Handling Report** issue describing what felt realistic
  and what felt off (wing behavior, sink, turns, ridge lift, thermals, VR
  comfort).
- Report bugs with your GPU, headset (or flat-screen), and logs.
- Suggest real flying sites that have open elevation/imagery data.

### 2. Data & documentation PRs (low review cost)
- Generic wing sheets in `equipment/` (no commercial product names without
  written manufacturer permission).
- Scenarios in `scenarios/`.
- Site definition files for `tools/site_pipeline/` (using open-licensed data
  only, with checksums and attribution recorded in `docs/dependencies.md`).
- Documentation improvements and typo fixes in `docs/`.

### 3. Code PRs (issue approval required)
- **Simulation core (`libwindsim/`):** read `AGENTS.md` (especially the
  dependency rule and determinism rules) and `docs/conventions.md` first.
- **Python tools (`tools/`):** use `uv` only (`uv run pytest`, `uv run ruff check`).
- **Unreal host (`unreal/WindSimUE/`):** never commit `Binaries/`,
  `Intermediate/`, `Saved/`, `DerivedDataCache/`, or raw Fab/MetaHuman/IGN
  assets.
- Run `.\scripts\ci.ps1` locally on Windows before submitting and note the
  result in your PR description.

## Licensing & privacy rules

- **License:** Code contributions are accepted under the **Apache License 2.0**
  (`LICENSE`). Original documentation, equipment sheets, and scenarios are
  accepted under **CC BY 4.0** (`LICENSE-DATA`).
- **No private flight tracks or pilot data:** Never commit real IGC tracks,
  pilot identities, notes, or consent records. Test fixtures must be synthetic.
- **No `thermal.kk7.ch` data** and no scraped site databases.
- **No commercial wing names** without explicit manufacturer agreement.
- **No Unreal Engine / MetaHuman / Fab assets** committed to the repository.

## Development setup

Follow [Building from source](docs/setup/building-from-source.md). It has three
levels: Python tools, the C++ simulation, and the Unreal game. You do not need
Unreal for the first two. Then read [AGENTS.md](AGENTS.md) for the dependency
and determinism rules, and [docs/conventions.md](docs/conventions.md) for units
and frames.
