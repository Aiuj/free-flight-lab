# ADR-0036: a base game with La Romanière, and other sites downloaded on demand

- **Status:** in review
- **Date:** 2026-12-30
- **Task:** P4-B16 and P4-B17 (owner requests)

## Context

The installer holds every site. With four of them it weighs 1.93 GB, close to the 2 GiB that GitHub accepts for a file of a release, and each new site adds several hundred megabytes. The design already describes a site as a downloadable package (§5.1).

The game loads only the level of the chosen site, so memory is not the problem: the download and the disk are.

## Options

1. **One installer for each group of sites.** Simple, but a player with two groups downloads the game twice.
2. **Unreal plugins or DLC, cooked apart from the game.** Meant for content added after a release. It needs a stored release version and another cook for each site.
3. **Unreal chunks.** One cook, one set of `pak`, `ucas` and `utoc` files for each site. Unreal mounts at the start whatever it finds under `Content/Paks`, sub-folders included.

## Decision

Option 3.

- **Base game:** the program, the start map, the equipment, every shared asset and La Romanière, which is the smallest site and the regression route. It flies without any pack or network.
- **Pack:** `sites/<id>`, `scenarios/<id>-*.json` and `WindSimUE/Content/Paks/sites/<id>`, in the layout of the installed game. Installing one is a copy, removing one is deleting these three.
- **One register**, `tools/release/site_packs.json`, gives each site its chunk. The cook (`UWindSimAssetManager`), the staging tool and the packaging script read it. A chunk number is never used again for another site.
- **The path decides the chunk**, not the references between assets. The default rules of Unreal would copy a shared texture into every pack. A site must therefore never use an asset of another site.
- **Compatibility key.** Cooked levels hold no field names, so a pack made for other classes may crash the game. The key is a digest of the stored fields of the C++ classes, the engine build, the render settings and the `format` number of the register. The base game and the packs both carry it, and the game leaves out a site whose key differs. Raise `format` by hand when a shared asset moves or the layout of the site data changes.
- **Update and removal.** The installer keeps the packs with the right key, removes the others and says which. The uninstaller removes every pack, and leaves settings and flights.

### Download from the game (P4-B17)

- **The player never handles a pack.** Every site is on the map. A click on one that is not on the machine downloads it, and *Go to the launch* opens it as soon as it is there, without a restart. It then stays on the disk and works offline.
- **Fixed address:** `https://github.com/Aiuj/free-flight-lab/releases/download/sites-<key>/<site>-<digest>.zip`. The release is named after the compatibility key, so each version of the game finds the files that suit it. **A published archive is never replaced or deleted**: a new content has a new name.
- **The catalog comes with the installer** (`sites/catalog.json`): address, size, SHA-256, places and names. The game asks nothing on the network before the player chooses a site, shows the map offline, and accepts only the exact file that the installer names. The price: a new site appears with a new version of the game.
- **Request:** a plain `GET` with the user agent `FreeFlightLab`. No identifier, no telemetry. GitHub sees the network address of the player, as for any download.
- **Safety:** https only, digest checked before anything is unpacked, and an archive may write only in the three places of its own site.
- **Interruptions:** a stopped or broken download goes on from where it was. The folder `sites/<id>` moves in last: without it the site does not exist.

## Consequences

- A change of a stored field, of the engine or of a render setting means new packs for every site. A change of the physics, the menus or the texts does not.
- Moustiers and Aiguines are one place with two levels, and so two packs. With only one of them the place works, but some launches are outside its detailed square.
- The archives must be online before the installer that names them. The files of a key stay online as long as a game with that key is in use.
- Without a network, an archive can still be unpacked by hand over the game folder.
