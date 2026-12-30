# Free Flight Lab

A paragliding simulator for PC, on the screen or in VR, over real French sites. Its purpose is mainly **educational**: feel how wind, relief and thermals carry a wing, and learn to read them.

> ## ⚠️ This is only a simulator
> **Never rely on it for a flight at a real site.** The sites, the air and the wing are estimates that no real flight has validated yet. It is not flight instruction, not a weather forecast and not a site guide. Learn with a school, and check the site, the weather and the airspace before any real flight. Read the full [disclaimer](DISCLAIMER.md).

## Where to go

| You want to | Go to |
|---|---|
| 🪂 **Fly**, on the screen or in a VR headset | **[Player guide](docs/player-guide.md)**: install, start, first flight, controls, problems. No programming tool needed |
| 🛠️ **Work on the source** or build the game | **[Building from source](docs/setup/building-from-source.md)**, then [CONTRIBUTING.md](CONTRIBUTING.md) |
| 💬 **Give your opinion** as a pilot | [What to report](docs/player-guide.md#10-tell-us-what-you-think) |

## Status (2026-12-30)

**Public alpha (stage P4).** [Download it from the releases page](https://github.com/Aiuj/free-flight-lab/releases): a Windows installer with La Romanière. The game downloads Annecy and the Verdon when you choose them. The game flies from take-off to landing on the PC of its author, on the screen and in a Quest 3. No one outside is known to have tried it yet.

| Works today | Not there yet |
|---|---|
| Three places and nine launches: La Romanière, Annecy and Moustiers – Verdon | A check by local pilots and against real flights |
| Take-off, brakes, weight shift, speed bar, big ears, collapses, stalls, spins, reserve | Measured performance of a real wing |
| Wind bent by the relief at La Romanière and Annecy, thermals, clouds, rotors, gusts | Today's real weather |
| Map menu, guided flight, routes with beacons, replay of a flight | Other game modes, multiplayer |
| Screen with keyboard or gamepad, and Quest 3 through Link | Other headsets, and the Quest without a PC |
| | Kitesurfing, planned after the paragliding release |

The game is in French and English. Coverage by stage: [design §9](docs/design/general-design.md#progress).

## Start in one minute

Install the game from the [releases page](https://github.com/Aiuj/free-flight-lab/releases), or use [a folder you built](docs/setup/building-from-source.md#level-3-the-game). The installer adds Start menu shortcuts for the screen and for VR.

| Mode | How |
|---|---|
| **On the screen** | Double-click `FreeFlightLab.exe`. Keyboard or gamepad. It opens on the screen even if a headset is plugged in |
| **In VR** (Quest 3) | Start Meta Horizon Link in the headset, then double-click `LANCER-EN-VR.bat` on the PC (or run `FreeFlightLab.exe -vr`) |

Then click a site and a launch on the map, set *Vol guide* to *OUI*, and choose *ALLER AU DECOLLAGE*. The [player guide](docs/player-guide.md) covers the rest.

---

# For contributors

## How it is built

```text
Unreal host (WindSimUE)          CLI / Python tools
  rendering, VR, input, audio       scripted runs, analysis, site pipeline
            \                          /
             +--- versioned C API ----+
                        |
       libwindsim (C++20): session, fixed ticks, replay
                        |
          sport modules: paragliding (kitesurfing later)
                        |
       world: terrain, wind, atmosphere, site packages
```

The simulation runs at a fixed rate on its own thread and never depends on rendering. The same code runs headless in tests and inside Unreal. Sports are separate modules, so kitesurfing can be added without touching paragliding.

| Layer | Technology |
|---|---|
| Simulation | C++20, CMake, Ninja, MSVC (`/W4 /WX /fp:precise /fp:except-`) |
| Host | Unreal Engine 5.8, OpenXR, Meta Quest 3 over Link |
| Tools and data pipeline | Python 3.13 managed with uv: NumPy, pyproj, Matplotlib, pytest, ruff |
| Wind over terrain | WindNinja 4.0.0 (OpenFOAM later) |
| Development | AI coding agents (Claude Code, Codex, Antigravity) under one human owner |

First steps, without Unreal or a C++ compiler:

```powershell
uv sync
.\scripts\test.ps1 -SkipCpp
uv run python -m tools.analysis.demo --out build/demo
```

## Roadmap

| Stage | What can be tested |
|---|---|
| P0 | Headless flight model, terrain and track alignment, ridge wind experiment, Unreal/OpenXR smoke test |
| P1 | Desktop ridge flight at La Romanière |
| P2 | Launch to landing in PCVR |
| P3 | Local lift and thermals checked against real flight days |
| P3T | Real thermals of the site, routes by level, difficulty modes |
| **P4** (now) | External alpha at both sites, Planfait by default |
| P5 | Paragliding release |
| Phase 2 | Kitesurfing (K0–K3) on the same core |

P0, P2 and P3 stay open until pilots, recorded flights and a mid-range graphics card confirm them. The next step is in the [P4 task board](docs/implementation/paragliding/p4-status.md#next-step).

## Documentation

| Document | Contents |
|---|---|
| **For players** | |
| [Player guide](docs/player-guide.md) | Install, screen and VR, first flight, controls, problems |
| [Disclaimer](DISCLAIMER.md) | What the simulator cannot tell you |
| **For contributors** | |
| [Building from source](docs/setup/building-from-source.md) | From a clone to the packaged game, by level |
| [Contributing](CONTRIBUTING.md) | Rules for issues and pull requests |
| [Adding a site](docs/setup/adding-a-site.md) | Build a new site from IGN data |
| [Conventions](docs/conventions.md) | Frames, units, wind and time |
| [Dependencies](docs/dependencies.md) | Approved libraries, data sources and licences |
| [Photorealistic assets](docs/setup/photorealistic-assets.md) | Optional MetaHuman and Fab assets |
| **Design and progress** | |
| [General design](docs/design/general-design.md) | Goals, architecture, physics, sites, phases, risks |
| [Decision records](docs/decisions/) | Why things are the way they are |
| [Stage plans and task boards](docs/implementation/paragliding/README.md) | What is done and what is next |
| [Flight handling notes](docs/setup/flight-handling.md) | Dated notes on each feature, with checklists to fly |
| [Open-source survey](docs/design/open-source-survey.md) | Projects that could be reused |
| **For the maintainer** | |
| [Local setup](docs/setup/local-setup.md) | The tools of the development PC |
| [AGENTS.md](AGENTS.md) | Rules for the AI coding agents |

## Data and privacy

Recorded flight tracks and pilot information are private. They stay outside the repository in `%WINDSIM_PRIVATE%` and are never published (see AGENTS.md §7). Terrain and other datasets are used under their own licences, recorded in the dependency register. The package for testers holds one generic wing. The source still contains a commercial wing name, to be removed or agreed before the repository goes public ([ADR-0019](docs/decisions/0019-open-source-with-donations.md)).

## License & Contributing

- **Code:** [Apache License 2.0](LICENSE)
- **Original documentation, equipment sheets, and scenarios:** [CC BY 4.0](LICENSE-DATA)
- **Third-party notices & data attributions:** [NOTICE](NOTICE) and [docs/dependencies.md](docs/dependencies.md)
- **Contributing:** [CONTRIBUTING.md](CONTRIBUTING.md) (issue-first policy, solo maintainer)
- **Code of Conduct:** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md)
- **Security & privacy reports:** [SECURITY.md](SECURITY.md)
