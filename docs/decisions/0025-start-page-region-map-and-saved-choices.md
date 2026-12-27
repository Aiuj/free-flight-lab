# ADR-0025: Start page over a relief map, and saved choices

| Field | Value |
|---|---|
| Status | Implementation awaiting review. Items 3 and 5 amended by [ADR-0028](0028-map-first-menus-and-latched-ears.md) |
| Stage | P4 (P4-A11, P4-A12) |
| Scope | `tools/site_pipeline/region.py`, `tools/link_card`, `scripts/link-card.ps1`, `unreal/WindSimUE` |
| Review date | P4 exit, after the owner's check |

## Context

The simulator opened in a window, on a list of settings over the loaded site. Changing site loaded its level at once, and nothing was kept between two runs. The owner asked for a full-screen start on a moving 3D map of the south of France with its sites, for saved choices, and for a start straight on a launch.

## Options for the map

1. **Streamed map tiles.** Rejected: the game must work offline.
2. **A drawn map.** Cheap, but not the relief the owner asked for.
3. **One mesh from IGN data.** Chosen: 641 × 641 heights and one photo of 8192 pixels, built on this machine like the sites.

## Decision

1. The map is a Lambert-93 square of 400 km, from the Mediterranean to Lake Annecy. Relief is drawn 2.5 times larger than life. A site outside the square needs a new region.
2. On a screen a camera glides to the chosen site. In the headset the map lies still like a table top, because a view that moves without the head makes people sick.
3. Choosing a site changes only the page. Its level loads when the flight starts. The page proposes the usual wind of that site.
4. Choices are kept in `Saved/WindSim/settings.json`: site, launch, wing, harness, pilot, air, controls, sound, window. Places and equipment are stored by name. A damaged file or an unknown name gives the defaults.
5. The row *Au prochain demarrage* chooses between this page and a start straight on the saved launch.
6. The game starts in a borderless full screen. F switches, and the choice is kept. `-windowed` wins.
7. **Meta Quest Link** shows only a name and images for apps from outside its store. It has no description field, so the short description is drawn on the wide images. `scripts/link-card.ps1` fills in our own entry, keeps the first one, and `-Restore` puts it back.

## Consequences

- The map is generated and not in the repository. Without it the page keeps a plain background.
- The map adds one 8192-pixel photo to the video memory while the page is open.
- The Link folder is not a documented interface. An update of Link may rewrite the entry. Run the script again then.

## Reproduce

```powershell
uv run python -m tools.site_pipeline.region
./scripts/unreal.ps1 build
./scripts/unreal.ps1 generate-region
./scripts/unreal.ps1 package
./scripts/link-card.ps1
```
