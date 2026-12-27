"""Generate the Unreal level of one site via UnrealEditor-Cmd.

Run through UE's embedded Python ONLY (never the uv environment; AGENTS.md §4):
    scripts/unreal.ps1 generate-site -Site <id>

The site definition is tools/site_pipeline/site_defs/<id>.json and the data comes from
tools.site_pipeline.build_site. Every site gets the same level (git-ignored derived assets):
- 4033x4033 Landscape with the 16K IGN BD ORTHO 20 cm photo and land cover detail
- Vegetation measured from LiDAR HD, tinted by the site's own photo
- With a far area (tools.site_pipeline.far): far landscape, lake, horizon and streamed forest
- Launch and landing windsocks, distant ground, sky, sun and fog (NO Lumen, NO ray tracing)
"""

import json
import os
import runpy
import tempfile
import unreal


TERRAIN_ASSETS_DIR = "/Game/Assets/Terrain"
DEFAULT_SITE_ID = "romaniere-barres-rouges"
GORGE_MIN_EV100 = 1.5  # Chosen by eye: open views keep their exposure


def import_terrain_pbr_dropins() -> int:
    """Import local CC0 Poly Haven 2K PBR terrain surfaces from %WINDSIM_DATA%/polyhaven_terrain.

    Places them at /Game/Assets/Terrain/T_<Biome>_<Map> so CreateSiteGroundMaterial
    automatically picks them up over the procedural fallback textures.
    """
    data_root = os.environ.get("WINDSIM_DATA", r"D:\windsim\data")
    src_dir = os.path.join(data_root, "polyhaven_terrain")
    if not os.path.isdir(src_dir):
        return 0

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    imported = 0
    for biome in ("Rock", "Grass", "Garrigue", "Forest"):
        for map_kind in ("Albedo", "Normal", "Roughness"):
            asset_name = f"T_{biome}_{map_kind}"
            png_path = os.path.join(src_dir, f"{asset_name}.png")
            if not os.path.isfile(png_path):
                continue

            task = unreal.AssetImportTask()
            task.set_editor_property("automated", True)
            task.set_editor_property("destination_name", asset_name)
            task.set_editor_property("destination_path", TERRAIN_ASSETS_DIR)
            task.set_editor_property("filename", png_path)
            task.set_editor_property("replace_existing", True)
            task.set_editor_property("save", False)
            asset_tools.import_asset_tasks([task])

            asset_path = f"{TERRAIN_ASSETS_DIR}/{asset_name}"
            tex = unreal.EditorAssetLibrary.load_asset(asset_path)
            if tex is None:
                unreal.log_warning(f"WindSimUE: Failed to import terrain PBR texture {png_path}")
                continue

            tex.set_editor_property("address_x", unreal.TextureAddress.TA_WRAP)
            tex.set_editor_property("address_y", unreal.TextureAddress.TA_WRAP)
            if map_kind == "Albedo":
                tex.set_editor_property("srgb", True)
                # The scans are 16-bit sRGB PNGs. Unreal reads 16-bit sources as linear unless told
                # otherwise, which washes the colours out.
                color_settings = tex.get_editor_property("source_color_settings")
                color_settings.set_editor_property(
                    "encoding_override", unreal.TextureSourceEncoding.TSE_S_RGB
                )
                tex.set_editor_property("source_color_settings", color_settings)
                tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
                tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
            elif map_kind == "Normal":
                tex.set_editor_property("srgb", False)
                tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
                tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
            else:
                tex.set_editor_property("srgb", False)
                tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
                tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)

            unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
            imported += 1

    if imported > 0:
        unreal.log(f"WindSimUE: Imported {imported} CC0 photogrammetry terrain PBR textures into {TERRAIN_ASSETS_DIR}")
    return imported


def get_repo_root() -> str:
    project_dir = unreal.Paths.project_dir()
    return os.path.abspath(os.path.join(project_dir, "..", ".."))


def load_site_definition(repo_root: str, site_id: str) -> dict:
    path = os.path.join(repo_root, "tools", "site_pipeline", "site_defs", site_id + ".json")
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)


def import_photo(png_path: str, asset_path: str) -> str:
    """Import one photo as an sRGB texture and return its asset path."""
    task = unreal.AssetImportTask()
    task.set_editor_property("automated", True)
    task.set_editor_property("destination_name", asset_path.rsplit("/", 1)[1])
    task.set_editor_property("destination_path", asset_path.rsplit("/", 1)[0])
    task.set_editor_property("filename", png_path)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = unreal.EditorAssetLibrary.load_asset(asset_path)
    if tex is None:
        raise RuntimeError(f"Failed to import {png_path}")
    tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    return asset_path


def spawn_scenery(actor_subsys, mesh, label: str) -> None:
    """Place a mesh made in site coordinates. The flight pawn hides it with the site."""
    actor = actor_subsys.spawn_actor_from_class(
        unreal.StaticMeshActor, unreal.Vector(0.0, 0.0, 0.0)
    )
    actor.set_actor_label(label)
    actor.set_editor_property("tags", ["WindSimSiteScenery"])
    comp = actor.static_mesh_component
    comp.set_static_mesh(mesh)
    comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    comp.set_cast_shadow(False)


def build_far_area(actor_subsys, terrain_dir: str, landcover_dir: str, far: dict, asset_dir: str,
                   far_photo: str, site_id: str) -> None:
    """Far landscape, lake, horizon and forest. The photo and the plants exist already."""
    lib = unreal.WindSimEditorLibrary
    far_meta_path = os.path.join(terrain_dir, "far_meta.json")
    splat = lib.build_site_landcover_splat_texture(
        os.path.join(landcover_dir, "far_classes.png"), f"{asset_dir}/T_FarLandcoverSplat"
    )
    if not splat:
        raise RuntimeError("Failed to build the far landcover splatmap")
    landscape = far["landscape"]
    material = lib.create_site_ground_material(
        far_photo, float(landscape["width_px"] - 1), splat, f"{asset_dir}/M_FarOrtho", False
    )
    with tempfile.TemporaryDirectory() as folder:
        meta_path = os.path.join(folder, "landscape.json")
        with open(meta_path, "w", encoding="utf-8") as f:
            json.dump(landscape, f)
        ground = lib.import_site_landscape(
            os.path.join(terrain_dir, "far_landscape_heightmap.png"), meta_path, material, "FarLandscape"
        )
    if material is None or ground is None:
        raise RuntimeError("Failed to import the far landscape")

    photo = import_photo(os.path.join(terrain_dir, "horizon_photo.png"), f"{asset_dir}/T_HorizonPhoto")
    tiles = lib.build_horizon_meshes(far_meta_path, photo, asset_dir)
    if not tiles:
        raise RuntimeError("Failed to build the horizon")
    for i, mesh in enumerate(tiles):
        spawn_scenery(actor_subsys, mesh, f"Horizon_{i}")
    if "lake" in far:
        lake = lib.build_lake_mesh(far_meta_path, far_photo, asset_dir)
        if lake is None:
            raise RuntimeError("Failed to build the lake")
        spawn_scenery(actor_subsys, lake, "Lake")
    if "landmarks" in far:
        landmarks = lib.build_landmarks_mesh(far_meta_path, asset_dir)
        if landmarks is None:
            raise RuntimeError("Failed to build the landmarks")
        spawn_scenery(actor_subsys, landmarks, "Landmarks")

    forest = actor_subsys.spawn_actor_from_class(
        unreal.WindSimForestStreamActor, unreal.Vector(0.0, 0.0, 0.0)
    )
    forest.set_actor_label("Forest")
    forest.configure_site(asset_dir, site_id)


def build_site_level() -> None:
    repo_root = get_repo_root()
    site_id = os.environ.get("WINDSIM_SITE") or DEFAULT_SITE_ID
    definition = load_site_definition(repo_root, site_id)
    unreal_cfg = definition.get("unreal", {})
    map_path = unreal_cfg.get("map", f"/Game/Maps/Site_{site_id}")
    asset_dir = unreal_cfg.get("asset_dir", f"/Game/Generated/Sites/{site_id}")
    # La Romaniere keeps its historical asset names.
    key = "Romaniere" if site_id == DEFAULT_SITE_ID else "Site"

    site_dir = os.path.join(repo_root, "sites", site_id)
    terrain_dir = os.path.join(site_dir, "terrain")
    landcover_dir = os.path.join(site_dir, "landcover")

    heightmap_path = os.path.join(terrain_dir, "ue_landscape_heightmap.png")
    meta_path = os.path.join(terrain_dir, "ue_terrain_meta.json")
    ortho_path = os.path.join(terrain_dir, "ortho_overview.png")
    ortho_tiles_dir = os.path.join(terrain_dir, "ortho_tiles")
    landcover_png_path = os.path.join(landcover_dir, "landcover_classes.png")
    veg_csv_path = os.path.join(landcover_dir, "vegetation_instances.csv")

    for req_path in (heightmap_path, meta_path, ortho_path, landcover_png_path, veg_csv_path):
        if not os.path.isfile(req_path):
            raise FileNotFoundError(
                f"Missing {req_path}. Run tools.site_pipeline.build_site --site {site_id}"
            )

    with open(meta_path, "r", encoding="utf-8") as f:
        meta = json.load(f)

    landscape_quads = float(meta.get("width_px", 4033) - 1)
    places = meta.get("places")
    if not places:
        raise RuntimeError(f"{meta_path} has no places. Rebuild the site data with build_site")
    landing = places["landing"]
    far = None
    far_meta_path = os.path.join(terrain_dir, "far_meta.json")
    if "far" in definition:
        with open(far_meta_path, "r", encoding="utf-8") as f:
            far = json.load(f)

    # 1. Generate lit stylized Provence foliage static meshes (+ M_ProvenceVertexColor with ISM enabled)
    if not unreal.WindSimEditorLibrary.generate_provence_foliage_meshes():
        raise RuntimeError("Failed to generate Provence foliage static meshes")

    runpy.run_path(os.path.join(os.path.dirname(__file__), "generate_cumulus.py"))

    # 1b. Generate PBR equipment materials (backlit ripstop M_ParagliderFabric + M_HarnessFabric)
    if not unreal.WindSimEditorLibrary.generate_equipment_materials():
        raise RuntimeError("Failed to generate PBR equipment materials")

    # 1c. Generate tileable PBR fallback terrain surfaces & import local CC0 photogrammetry drop-ins if present
    if not unreal.WindSimEditorLibrary.generate_terrain_fallback_surfaces():
        raise RuntimeError("Failed to generate fallback PBR terrain surfaces")
    import_terrain_pbr_dropins()

    # 2. Stitch 16384x16384 IGN BD ORTHO texture from 20 cm tiles (falling back to 4K overview)
    ortho_asset_path = ""
    if os.path.isdir(ortho_tiles_dir):
        ortho_asset_path = unreal.WindSimEditorLibrary.build_site_ortho_high_res_texture(
            ortho_tiles_dir, f"{asset_dir}/T_{key}Ortho16K"
        )
    if not ortho_asset_path:
        raise RuntimeError("Failed to build the 16K photo mosaic from the 20 cm tiles")

    # The plants of a far area stand on the far photo, those of a plain site on the detailed one.
    foliage_args = (ortho_asset_path, asset_dir)
    far_photo = ""
    if far is not None:
        far_photo = unreal.WindSimEditorLibrary.build_site_ortho_high_res_texture(
            os.path.join(terrain_dir, "far_ortho_tiles"), f"{asset_dir}/T_FarOrtho16K"
        )
        if not far_photo:
            raise RuntimeError("Failed to build the far photo")
        b = far["bounds_enu_m"]
        alpine = definition.get("vegetation") == "alpine"
        centre = ((b["x_min"] + b["x_max"]) / 2, (b["y_min"] + b["y_max"]) / 2)
        foliage_args = (far_photo, asset_dir, *centre, b["x_max"] - b["x_min"], alpine)
    if not unreal.WindSimEditorLibrary.generate_photo_foliage(*foliage_args):
        raise RuntimeError("Failed to generate photo-tinted foliage")

    # 2b. Convert landcover_classes.png into a smooth RGBA biome splatmap for PBR detail blending
    splat_asset_path = unreal.WindSimEditorLibrary.build_site_landcover_splat_texture(
        landcover_png_path, f"{asset_dir}/T_{key}LandcoverSplat"
    )
    if not splat_asset_path:
        raise RuntimeError("Failed to build the landcover splatmap")

    ortho_mat = unreal.WindSimEditorLibrary.create_site_ground_material(
        ortho_asset_path, landscape_quads, splat_asset_path, f"{asset_dir}/M_{key}Ortho", far is None
    )
    if ortho_mat is None:
        raise RuntimeError("Failed to create the landscape material")

    # 3. Create the site level
    level_subsys = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_subsys = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    if not level_subsys.new_level(map_path):
        raise RuntimeError(f"Failed to create level {map_path}")

    # 4. Mediterranean SkyAtmosphere, Sun DirectionalLight, SkyLight, and subtle HeightFog (NO Lumen/RT)
    sky_atmo = actor_subsys.spawn_actor_from_class(
        unreal.SkyAtmosphere, unreal.Vector(0.0, 0.0, 0.0)
    )
    sky_atmo.set_actor_label("P1_SkyAtmosphere")

    # Provence afternoon sun from South-Southwest
    sun = actor_subsys.spawn_actor_from_class(
        unreal.DirectionalLight,
        unreal.Vector(0.0, 0.0, 50000.0),
        unreal.Rotator(-42.0, -60.0, 0.0),
    )
    sun.set_actor_label("P1_SunLight")
    sun_comp = sun.light_component
    sun_comp.set_mobility(unreal.ComponentMobility.MOVABLE)
    sun_comp.set_intensity(9.5)

    sky_light = actor_subsys.spawn_actor_from_class(
        unreal.SkyLight, unreal.Vector(0.0, 0.0, 20000.0)
    )
    sky_light.set_actor_label("P1_SkyLight")
    sky_light.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky_light.light_component.set_intensity(1.4)
    sky_light.light_component.set_editor_property("real_time_capture", True)
    sky_light.light_component.set_editor_property("lower_hemisphere_is_black", False)

    fog = actor_subsys.spawn_actor_from_class(
        unreal.ExponentialHeightFog, unreal.Vector(0.0, 0.0, 0.0)
    )
    fog.set_actor_label("P1_HeightFog")
    fog.component.set_fog_density(0.004)

    # The bottom of a gorge must stay darker than its rims. Automatic exposure would burn the image.
    if definition.get("vegetation") == "haute-provence":
        volume = actor_subsys.spawn_actor_from_class(
            unreal.PostProcessVolume, unreal.Vector(0.0, 0.0, 0.0)
        )
        volume.set_actor_label("P4_Exposure")
        volume.set_editor_property("unbound", True)
        settings = volume.get_editor_property("settings")
        settings.set_editor_property("override_auto_exposure_min_brightness", True)
        settings.set_editor_property("auto_exposure_min_brightness", GORGE_MIN_EV100)
        volume.set_editor_property("settings", settings)

    # 5. Import the 4033x4033 site Landscape with exact libwindsim height parity
    landscape = unreal.WindSimEditorLibrary.import_site_landscape(
        heightmap_path, meta_path, ortho_mat
    )
    if landscape is None:
        raise RuntimeError("Failed to import the Unreal Landscape")
    if far is not None:
        build_far_area(actor_subsys, terrain_dir, landcover_dir, far, asset_dir, far_photo, site_id)

    # 5b. Continue the ground from the site edge to the horizon. It lies below the lowest terrain
    #     point and has no collision, so it never affects flight or landing.
    distant_mat = unreal.WindSimEditorLibrary.create_distant_ground_material(
        ortho_asset_path, f"{asset_dir}/M_DistantGround"
    )
    if distant_mat is None:
        raise RuntimeError("Failed to create M_DistantGround")
    # Under a horizon mesh it only fills the view beyond the last mountains.
    ground_low_m = int(meta["elevation_m"]["min_m"]) - 2 if far is None else 100.0
    distant = actor_subsys.spawn_actor_from_class(
        unreal.StaticMeshActor,
        unreal.Vector(0.0, 0.0, ground_low_m * 100.0),
    )
    distant.set_actor_label("P1_DistantGround")
    width = 80000.0 if far is None else 240000.0  # metres
    distant.set_actor_scale3d(unreal.Vector(width, width, width))
    if far is not None:
        distant.set_editor_property("tags", ["WindSimSiteScenery"])
    distant_comp = distant.static_mesh_component
    distant_comp.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Plane"))
    distant_comp.set_material(0, distant_mat)
    distant_comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    distant_comp.set_cast_shadow(False)

    # 6. Spawn Provence Vegetation HISM actor + Launch 1875 / Landing 1876 windsock markers
    veg_actor = actor_subsys.spawn_actor_from_class(
        unreal.WindSimVegetationActor, unreal.Vector(0.0, 0.0, 0.0)
    )
    veg_actor.set_actor_label("P1_ProvenceVegetation")
    veg_actor.configure_site(asset_dir, site_id, landing["east_m"], landing["north_m"])
    veg_actor.set_actor_location(unreal.Vector(0.0, 0.0, 0.0), False, False)
    if far is not None:
        veg_actor.set_editor_property("rocks_only", True)
    count = veg_actor.populate_from_csv(veg_csv_path)
    if count <= 0 and far is None:
        raise RuntimeError(f"No vegetation instances loaded from {veg_csv_path}")
    unreal.log(f"WindSimUE: Populated {count} vegetation HISM instances")
    veg_actor.build_launch_and_landing_markers(places["launch"]["up_m"], landing["up_m"])

    # 7. Spawn visual-only Recorded Path Overlay actor
    overlay_actor = actor_subsys.spawn_actor_from_class(
        unreal.WindSimPathOverlayActor, unreal.Vector(0.0, 0.0, 0.0)
    )
    overlay_actor.set_actor_label("P1_RecordedPathOverlay")
    overlay_actor.set_actor_location(unreal.Vector(0.0, 0.0, 0.0), False, False)

    # 8. PlayerStart in the air, 40 m south of the launch and 24 m above it
    player_start = actor_subsys.spawn_actor_from_class(
        unreal.PlayerStart,
        unreal.Vector(
            places["launch"]["east_m"] * 100.0,
            4000.0 - places["launch"]["north_m"] * 100.0,
            (places["launch"]["up_m"] + 24.0) * 100.0,
        ),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    player_start.set_actor_label("P1_AirborneStart")

    if not level_subsys.save_current_level():
        raise RuntimeError(f"Failed to save level {map_path}")

    unreal.log(f"WindSimUE: Successfully generated site level {site_id} at {map_path}")


if __name__ == "__main__":
    build_site_level()
