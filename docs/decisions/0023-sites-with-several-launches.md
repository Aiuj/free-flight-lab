# ADR-0023: Sites with several launches, and the vegetation of the Verdon

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-A9) |
| Scope | `tools/site_pipeline/`, `tools/thermals/`, `tools/routes/`, `unreal/WindSimUE` |
| Review date | P4 exit, after the owner's flight |

## Context

The owner asked for Montdenier, Courchon and Aiguines, with the whole bowl of Moustiers to fly in, full IGN detail and the right plants. Montdenier, Courchon and the landing at Reine Jeanne fit in one 5.2 km square, but only if the square is not centred on a launch. Aiguines is 9 km further south.

## Options

1. **One site with the square on Moustiers.** One level, but the launch at Aiguines and the entrance of the gorge get only 5 m ground and a 1.3 m photo.
2. **Two sites that overlap.** Chosen. Each has full detail where its pilots fly low, and both contain all the launches and landings.
3. **A larger detailed area.** Rejected for the data and video memory, as in [ADR-0022](0022-large-sites-and-site-choice.md).

## Decision

1. A site definition may add `centre`, the middle of the detailed square and the origin of the site frame. Without it the launch stays the origin, so earlier sites do not change.
2. The main launch and the main landing must be inside the square. Thermals, routes and the player start use the position of the launch instead of the origin.
3. A third vegetation profile, `haute-provence`, uses the oak and pine meshes of Provence with the forest stands of BD Forêt V2. Mixed stands keep their leading side: 30 % conifers when broadleaves lead, 70 % when conifers lead. Shrubs are kept from 2.5 m in the far area. Species are *estimates*.
4. The bed of a lake inside the detailed square is lowered by 3 m in the drawn ground, as in the far area. Collision does not change. Annecy gets this at its next rebuild.
5. When no beginner route reaches the main landing, the search tries the other landings.
6. Levels with this profile limit automatic exposure from below (EV100 1.5, chosen by eye). Without it the shaded gorge was burnt white.

## Consequences

- Thermals and routes of La Romanière and Annecy regenerate byte for byte.
- The two levels share most of their far area, about 1.3 GB of downloads each.
- Aiguines has no level 1 route: the only landing is 3.3 km from the launch. `tools.routes.propose` reports this and ends with code 1.

## Reproduce

For `moustiers-verdon`, then `aiguines-verdon`:

```powershell
uv run python -m tools.site_pipeline.build_site --site moustiers-verdon --verify-only
uv run python -m tools.thermals.build --site moustiers-verdon
uv run python -m tools.routes.propose --site moustiers-verdon
./scripts/unreal.ps1 build
./scripts/unreal.ps1 generate-site -Site moustiers-verdon
```

## Amendment: one place in the menu (2026-12-28, P4-A22, owner request)

The two levels of the Verdon have the same four launches, so the menu showed the same place twice. The data stays in two sites. A definition may add `place` (`id`, `name`, `main`): the map and the list show one entry for it, *Moustiers - Verdon*, and choosing a launch takes the level that has it in its detailed square. Saved choices and flight traces still name the level.
