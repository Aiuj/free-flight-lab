"""Generate the minimal P0 Unreal Engine 5.8 smoke test level via UnrealEditor-Cmd.

Run through UE's embedded Python ONLY (never the uv environment; AGENTS.md §4):
    UnrealEditor-Cmd.exe WindSimUE.uproject -ExecutePythonScript=Scripts/generate_p0_level.py -unattended -nopause -nullrhi -nosound

Creates /Game/Maps/P0_SmokeTest with:
- SkyAtmosphere
- DirectionalLight (atmosphere sun light)
- SkyLight
- ExponentialHeightFog
- Flat test ground surface (1000 m x 1000 m)
- PlayerStart at (0, 0, 200) cm
No Lumen and no ray tracing (configured in Config/DefaultEngine.ini per design §3.1).
"""

import unreal


MAP_PATH = "/Game/Maps/P0_SmokeTest"


def build_p0_level() -> None:
    level_subsys = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_subsys = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    if not level_subsys.new_level(MAP_PATH):
        raise RuntimeError(f"Failed to create new level at {MAP_PATH}")

    # Sky Atmosphere
    sky_atmo = actor_subsys.spawn_actor_from_class(
        unreal.SkyAtmosphere, unreal.Vector(0.0, 0.0, 0.0)
    )
    sky_atmo.set_actor_label("P0_SkyAtmosphere")

    # Directional Light (Sun)
    sun = actor_subsys.spawn_actor_from_class(
        unreal.DirectionalLight,
        unreal.Vector(0.0, 0.0, 5000.0),
        unreal.Rotator(-40.0, -35.0, 0.0),
    )
    sun.set_actor_label("P0_SunLight")
    sun_comp = sun.light_component
    sun_comp.set_mobility(unreal.ComponentMobility.MOVABLE)
    sun_comp.set_intensity(8.0)

    # Sky Light
    sky_light = actor_subsys.spawn_actor_from_class(
        unreal.SkyLight, unreal.Vector(0.0, 0.0, 1000.0)
    )
    sky_light.set_actor_label("P0_SkyLight")
    sky_light.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky_light.light_component.set_editor_property("real_time_capture", True)

    # Exponential Height Fog
    fog = actor_subsys.spawn_actor_from_class(
        unreal.ExponentialHeightFog, unreal.Vector(0.0, 0.0, 0.0)
    )
    fog.set_actor_label("P0_HeightFog")

    # Flat test ground surface (1000 m x 1000 m; BasicShapes/Plane is 100 cm x 100 cm)
    ground = actor_subsys.spawn_actor_from_class(
        unreal.StaticMeshActor, unreal.Vector(0.0, 0.0, 0.0)
    )
    ground.set_actor_label("P0_FlatTestTerrain")
    plane_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Plane")
    if plane_mesh is not None:
        ground.static_mesh_component.set_static_mesh(plane_mesh)
    ground.set_actor_scale3d(unreal.Vector(1000.0, 1000.0, 1.0))

    # PlayerStart at 2 m above ground
    player_start = actor_subsys.spawn_actor_from_class(
        unreal.PlayerStart, unreal.Vector(0.0, 0.0, 200.0)
    )
    player_start.set_actor_label("P0_PlayerStart")

    if not level_subsys.save_current_level():
        raise RuntimeError(f"Failed to save level {MAP_PATH}")

    unreal.log(f"WindSimUE: Generated P0 smoke level at {MAP_PATH}")


if __name__ == "__main__":
    build_p0_level()
