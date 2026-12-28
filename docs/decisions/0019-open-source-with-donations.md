# ADR-0019: Publish as open source, funded by voluntary donations

| Field | Value |
|---|---|
| Status | Intent stated by the owner (2026-12-24). **Apache-2.0** (code) + **CC BY 4.0** (docs/data) added on 2026-12-24. The repository is public and `v0.1.0-alpha` is a pre-release (seen on 2026-12-28) |
| Scope | The whole repository, packaged builds, third-party data |
| Review date | Before the repository is made public |

## Context

The owner wants to publish the simulator as open source with a "Buy Me a Coffee" link. The GitHub repository is private and has no licence file.

## Decision

The project is free and open source. Donations are voluntary and unlock nothing: no paid build, paid feature or advertising.

## Licence (chosen 2026-12-24)

- **Code:** **Apache-2.0** (`LICENSE`) — permissive, explicit patent grant, compatible with Unreal Engine EULA and current dependencies (`MPL-2.0` Eigen with `EIGEN_MPL2_ONLY`, `BSL-1.0` Catch2, `MIT` `nlohmann/json`, `BSD-3-Clause` `pybind11`).
- **Original docs, equipment sheets, scenarios:** **CC BY 4.0** (`LICENSE-DATA`).
- **Third-party notices & attributions:** `NOTICE`.

GPL and LGPL are not suitable: the Unreal Engine EULA restricts combining the engine with copyleft code. Check the current EULA text before publishing.

The licence covers only our own work. Engine code is never included. Datasets keep their own licences and attribution (IGN Licence Ouverte, Poly Haven CC0).

## Third-party flight data

- **thermal.kk7.ch (CC BY-NC-SA 4.0).** Its author counts paid apps, paid features, ads and commercial services as commercial. Donations are not listed: ask him before relying on it. Never commit its data or ship it in a build. A share-alike licence may also conflict with the Unreal Engine EULA. At most, a user loads hotspots they downloaded themselves.
- **Flight tracks.** Publication makes the aggregation and permission rules of the [P3T plan](../implementation/paragliding/p3t-thermals-and-routes.md#where-the-tracks-can-come-from) binding: only committed aggregates that the source allows.

## Before making the repository public

| # | Item | By |
|---|---|---|
| 1 | Choose the licence, add `LICENSE` and a `NOTICE` with data attributions | **Done** (`LICENSE`, `LICENSE-DATA`, `NOTICE`) |
| 2 | Replace the commercial wing name by a generic one (sheet, catalog, code, tests, docs) | **Done** 2026-12-27: `light-en-b-24`, "Voile plume EN-B 24" (*Fuchsia* since 2026-12-28). The name stays in the check that keeps it out of packages |
| 2b | Replace the livery that followed the colours and pattern of the commercial wing | **Done** 2026-12-27: *Relief*, contour lines drawn for this project (`contour_map` in `WindSimCanopyComponent.cpp`). On 2026-12-28 the owner asked for the colours of their wing again: *Fuchsia* takes the colours, with our own drawing ([ADR-0031](0031-guide-path-and-wing-classes.md)). To look at again before publishing |
| 3 | Commit author email | **Done** 2026-12-27: this repository starts from one commit, signed with a GitHub no-reply address. The earlier history stays in a private archive |
| 4 | Choose what is published | **Done** 2026-12-27: `main` only, without the earlier branches |
| 5 | Remove the generated `SecurityToken` from `unreal/WindSimUE/Config/DefaultEngine.ini` | **Done** 2026-12-27. The Android file server plugin that generates it is off, so the editor does not write a new one. |
| 6 | Add `.github/FUNDING.yml` (`buy_me_a_coffee: <username>`) and a README link | Template added (commented); fill in username before publish |
| 7 | README: what can be built without the owner's machine, and a safety notice (a game, not flight training; not a guide to real routes or conditions) | **Done** (safety notice & pilot section added) |
| 8 | Check the MetaHuman, Unreal Engine and FFVL coordinate terms for a public repository and free packaged builds | **Done** 2026-12-28: checked by the owner |
| 9 | Full review of every tracked file and of the history for private data | **Done** 2026-12-28: checked by the owner |

## Checked on 2026-12-24

A quick scan found no private track, pilot record or credential in tracked files, apart from the token in item 5. Committed IGC files are synthetic fixtures. This is not the full review of item 9.
