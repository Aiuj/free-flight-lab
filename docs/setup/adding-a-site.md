# Adding a site

One definition file and two commands build a new site at the same level of detail as La Romanière–Barres Rouges ([ADR-0018](../decisions/0018-site-level-of-detail.md)).

**What you get:** the site's data and its own Unreal level. With a `far` block, scenarios and thermals (steps 1 and 6), the site also appears in the start menu. Annecy is the example to copy ([ADR-0022](../decisions/0022-large-sites-and-site-choice.md)).

**What needs one more step:** wind bent by the terrain (step 6). La Romanière and Annecy have a WindNinja library. Moustiers and Aiguines do not yet.

## What every site gets

| Item | Value |
|---|---|
| Detailed area | 5.2 × 5.2 km, centred on the launch or on a chosen point |
| Ground | IGN LiDAR HD 0.5 m, on a 1 m site grid and a 4033 × 4033 Unreal landscape |
| Aerial photo | IGN BD ORTHO 20 cm: 16K macro texture and 64 detail tiles |
| Plants | Position, height and crown measured from LiDAR HD, at most 100,000, tinted from the site's photo |
| Around the site | Distant ground to the horizon, sky, sun, fog, launch and landing windsocks |

## Limits

- **Mainland France only.** LiDAR HD and BD ORTHO are IGN products. The build stops when LiDAR HD has gaps over the site. Another country needs a new source in the pipeline.
- **The main launch and landing must be within 2.4 km** of the centre of the detailed area, east–west and north–south.
- **Three kinds of vegetation.** `provence` suits garrigue and pine, `haute-provence` suits oak, pine and heath in the hills, `alpine` suits beech, spruce and fir. Species are *estimates*.
- **Beyond the square, detail is lower.** The optional far area has 5 m ground and a photo of about 1.3 m per pixel.

## Steps

### 1. Write the definition

Copy `tools/site_pipeline/site_defs/romaniere-barres-rouges.json` to `tools/site_pipeline/site_defs/<id>.json`. The id uses lowercase letters, digits and dashes.

| Field | Meaning |
|---|---|
| `id`, `name` | Folder name under `sites/` and display name |
| `launch`, `landing` | `name`, `lat_deg`, `lon_deg`, `elevation_ffvl_m` and, if known, `ffvl_id` |
| `excluded_ffvl_records` | FFVL records that are not this site |
| `max_plant_height_m` | Taller LiDAR returns are treated as masts. 30 m in Provence, more for tall forests (up to 60) |

Optional fields, used by `annecy-planfait.json` and `moustiers-verdon.json`:

| Field | Meaning |
|---|---|
| `centre` | `lat_deg` and `lon_deg` of the middle of the detailed area, when several places must share it ([ADR-0023](../decisions/0023-sites-with-several-launches.md)) |
| `vegetation` | `alpine` or `haute-provence`, or leave it out for Provence |
| `far` | Blocks of 5.2 km to add on each side, and the name of the lake |
| `far.lake_arm`, `far.bridge`, `far.campsite` | BD TOPO ids (`cleabs`) of a river that the lake backs up into, a bridge and a campsite. Visual only |
| `launches`, `landings` | Other places to start from and land at, anywhere in the far area |
| `heading_deg`, `wind_from_deg`, `wind_sector_deg` | For each launch: the run, the wind that suits it, and the published winds as two bearings, clockwise |
| `thermal_places`, `thermal_top_m` | Known thermal places and the highest thermal top |
| `open_fields` | Fields that count as safe landings when routes are rated |
| `routes` | Named routes built from thermal places |

Remove the `sources` and `unreal` keys. They only keep La Romanière's historical file and asset names.

Check the coordinates against the FFVL record and, if possible, a local pilot.

### 2. Approve the download (owner)

The [dependency register](../dependencies.md#5-geospatial--site-data-sources) approves IGN downloads for the La Romanière area. Add the new area there before downloading. Expect about 1.2 GB of downloads in `%WINDSIM_DATA%` and about 1.4 GB of derived data.

### 3. Build the data

```powershell
uv run python -m tools.site_pipeline.build_site --site <id>
```

This downloads the tiles, builds terrain, photo and vegetation into `sites/<id>/` (git-ignored), then runs the detail check. It must end with `Site detail check: PASS`. A warning about launch or landing elevation usually means wrong coordinates.

Commit the checksum files it creates, `tools/site_pipeline/<id>_lidar_sources.json`, `<id>_ortho_sources.json` and, with a far area, `<id>_far_sources.json`, with the definition. Later runs verify the tiles against them, and `--verify-only` never downloads.

After a change of launches or landings only, no rebuild is needed. This updates the places, and stops if a launch does not run downhill into its wind. Then propose the routes again (step 6).

```powershell
uv run python -m tools.site_pipeline.places --site <id>
```

### 4. Build the level

Close the Unreal editor, then:

```powershell
./scripts/unreal.ps1 build
./scripts/unreal.ps1 generate-site -Site <id>
```

The level is `/Game/Maps/Site_<id>` with its assets in `/Game/Generated/Sites/<id>/`. Both are git-ignored and can be regenerated. `generate-p1` still builds La Romanière.

The site also appears with a pin on the map of the start page, if it lies in the 400 km square between the Mediterranean and Lake Annecy ([ADR-0025](../decisions/0025-start-page-region-map-and-saved-choices.md)). That map is built once per machine: `uv run python -m tools.site_pipeline.region`, then `./scripts/unreal.ps1 generate-region`.

### 5. Look at it (owner)

Open the level in the editor and check:

- [ ] The landing T stands where the site expects it.
- [ ] Ridges, rock bands and gullies are recognisable.
- [ ] The photo lines up with the relief (paths, field edges, roofs).
- [ ] Plant density and heights look plausible. No plants float or stand on buildings.
- [ ] No hole or step at the edge of the detailed square, apart from the drop to the flat distant ground.

Only a person can mark these as passed.

### 6. Add wind, thermals and routes

```powershell
uv run python -m tools.windninja.library --site <id>   # WindNinja, 16 directions or more
uv run python -m tools.thermals.build --site <id>      # sites/<id>/thermal/thermals.json
uv run python -m tools.routes.propose --site <id>      # sites/<id>/sports/paragliding/routes.json
```

Without tracks the thermals come from sun, slope and land cover. They are *estimates*. With tracks in `%WINDSIM_PRIVATE%\tracks\<id>\`, the second command also writes a private prediction report ([steps](../implementation/paragliding/p3t-owner-handover.md#3-when-tracks-arrive)).

Put a thermal place on the face below a launch, not on its crest. On the crest a wing that circles low hits the ground.

To fly the site, copy the nine `scenarios/annecy-planfait-*.json` files under the new id and set their start, landing and wind.

### 7. Give it to players

Add the site to [site_packs.json](../../tools/release/site_packs.json) with the next free chunk number. Never use a number again. `package -Standalone` then makes its pack ([ADR-0036](../decisions/0036-site-packs.md)). The level must not use an asset of another site: shared assets stay outside `/Game/Generated/Sites`.
