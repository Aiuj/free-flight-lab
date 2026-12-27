# Photorealistic Asset Drop-In Guide (UE 5.8)

Free Flight Lab ships with deterministic procedural fallbacks (so headless CI and clean checkouts work without external downloads), **and** automatically upgrades to photorealistic MetaHuman / Fab / Quixel Megascans assets whenever they are placed in `/Game/Assets/`.

No C++ edits are required after importing assets to these paths.

## Enabled UE 5.8 Plugins

`unreal/WindSimUE/WindSimUE.uproject` enables:
- **`ControlRig`** & **`IKRig`** — for driving MetaHuman/skeletal pilot hands and legs from the live brake toggles and VR Touch controllers.
- **`Fab`** — built-in Unreal Engine 5.8 asset browser for free Quixel Megascans Mediterranean foliage, rocks, and equipment meshes.

*(To author a MetaHuman directly inside UE 5.8, you may also tick **MetaHuman Character** in **Edit → Plugins**.)*

## Automatic Drop-In Asset Paths

| Category | Unreal Asset Path | Asset Type | Runtime Behavior |
|---|---|---|---|
| **Pilot (Male / Default)** | `/Game/Assets/Pilot/SK_Pilot` | `USkeletalMesh` | Replaces procedural pilot body & head in `UWindSimHarnessComponent` |
| **Pilot (Female, optional)** | `/Game/Assets/Pilot/SK_Pilot_Female` | `USkeletalMesh` | Used when Female pilot is selected in menu (falls back to `SK_Pilot`) |
| **Pilot parts (optional)** | `/Game/Assets/Pilot/SK_Pilot_Face`, `SK_Pilot_Outfit`, `SK_Pilot_Feet` | `USkeletalMesh` | Separate MetaHuman meshes that copy the pose of `SK_Pilot`. The face shows only in the external camera |
| **Pod Harness** | `/Game/Assets/Equipment/SM_HarnessPod` | `UStaticMesh` | Replaces procedural pod harness while keeping live `M_VarioScreen` |
| **Open Harness** | `/Game/Assets/Equipment/SM_HarnessOpen` | `UStaticMesh` | Replaces procedural open harness while keeping live `M_VarioScreen` |
| **Provence Pine (HISM)** | `/Game/Assets/Foliage/SM_Pine` | `UStaticMesh` | Automatically un-hides `PineForestHism` with its own PBR materials |
| **Provence Oak (HISM)** | `/Game/Assets/Foliage/SM_Oak` | `UStaticMesh` | Automatically un-hides `ScatteredOakHism` with its own PBR materials |
| **Garrigue Shrub (HISM)** | `/Game/Assets/Foliage/SM_Garrigue` | `UStaticMesh` | Automatically un-hides `GarrigueShrubHism` with its own PBR materials |
| **Limestone Rock (HISM)** | `/Game/Assets/Foliage/SM_Rock` | `UStaticMesh` | Automatically un-hides `LimestoneRockHism` with its own PBR materials |

### Terrain PBR Surface Drop-Ins (Hybrid Ortho + Landcover + Triplanar Cliff Material)

`M_RomaniereOrtho` blends the 16K IGN BD ORTHO aerial photo with 4 tileable PBR ground surfaces driven by `T_RomaniereLandcoverSplat` (R=Rock, G=Grass, B=Garrigue, A=Forest) plus slope-based biplanar/triplanar rock projection on cliffs (>33°).

Out of the box it uses generated tileable fallback textures under `/Game/Generated/Romaniere/Surfaces/`. Drop free Fab / Quixel Megascans surface textures into `/Game/Assets/Terrain/` and re-run `scripts/unreal.ps1 generate-p1` to automatically upgrade the terrain (or swap them live via Material Parameters on `M_RomaniereOrtho`):

| Surface Biome | Albedo (`sRGB`) | Normal (`TC_Normalmap`) | Roughness (`Linear`) | Used For |
|---|---|---|---|---|
| **Limestone Rock** | `/Game/Assets/Terrain/T_Rock_Albedo` | `/Game/Assets/Terrain/T_Rock_Normal` | `/Game/Assets/Terrain/T_Rock_Roughness` | Bare rock, outcrops, and **triplanar steep cliff faces** (Les Barres Rouges) |
| **Dry Grass / Meadow** | `/Game/Assets/Terrain/T_Grass_Albedo` | `/Game/Assets/Terrain/T_Grass_Normal` | `/Game/Assets/Terrain/T_Grass_Roughness` | Launch/landing meadows and open valley fields |
| **Garrigue / Rocky Soil** | `/Game/Assets/Terrain/T_Garrigue_Albedo` | `/Game/Assets/Terrain/T_Garrigue_Normal` | `/Game/Assets/Terrain/T_Garrigue_Roughness` | Scrub slopes, trails, and calcareous rocky ground |
| **Forest Floor** | `/Game/Assets/Terrain/T_Forest_Albedo` | `/Game/Assets/Terrain/T_Forest_Normal` | `/Game/Assets/Terrain/T_Forest_Roughness` | Pine needles and shaded humus under tree cover |

## VR Performance Rules (Quest 3, 72 / 90 Hz)

1. **MetaHuman / Pilot:** Use **LOD 1 or LOD 2** and **Hair Cards** (never Groom/Strand hair in VR). Wear a paragliding helmet or hide the head bone in first-person VR.
2. **Foliage (100,000 HISM instances):** Always import Megascans trees/shrubs with **Medium/Low LODs + distant billboard/impostor LODs** and keep Lumen/Ray Tracing disabled (`DefaultEngine.ini` enforces Forward Shading + 4x MSAA).
3. **Licences & Git:** Record any external Fab/Quixel/MetaHuman assets in [docs/dependencies.md](../dependencies.md) before committing, and commit binary `.uasset` files via Git LFS only (or keep them local).

## The generated MetaHuman pilots

```powershell
./scripts/unreal.ps1 generate-pilot
```

This makes a male and a female pilot in `/Game/Generated/Pilot/` in under a minute, offline and without an Epic account. The MetaHuman plugin bundled with UE 5.8 makes the bodies. The simulator adds the flight suit, gloves, boots, gaiter and full-face helmet. The project does not enable the plugin, and the packaged game does not need it. The files are git-ignored, so run the command again on a new checkout.

These pilots have no face, because the helmet covers it. The harness is built in code. Another one can be dropped in at the harness paths in the table above.

Review shots on the desktop: `-WindSimExternal`, `-WindSimAirborne`, `-WindSimFemale` and `-WindSimView=East,North,Up,Yaw,Pitch`.

## Your own MetaHuman, with a face (optional, owner)

The simulator seats and moves any character whose bones have the UE5 or MetaHuman names (`head`, `upperarm_l`, `thigh_l` and so on). It puts the head at the eyes, the hands closed on the brake toggles and the feet on the speed bar or in the pod, and leans the body with weight shift. In first person the head is hidden. A mesh with other bones is refused with a warning in the log and the built-in pilot stays.

Owner steps:

1. In the editor, tick **MetaHuman Character** in **Edit → Plugins** and restart. It ships with UE 5.8.
2. Create a MetaHuman Character asset, choose a body and long-sleeved clothing, and use hair cards or a helmet.
3. Sign in to Epic when asked (rigging and skin textures come from its cloud), then assemble it for the game with the medium or low quality preset.
4. Copy the body mesh to `/Game/Assets/Pilot/SK_Pilot`, and the face, clothing and shoes to the part names in the table above. A single merged mesh needs only `SK_Pilot`.
5. Package again and check the hands in the headset.

A pilot at `/Game/Assets/Pilot/` always replaces the generated one.
