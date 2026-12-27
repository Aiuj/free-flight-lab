"""Build the relief map of the start page via UnrealEditor-Cmd (ADR-0025).

Run through UE's embedded Python ONLY: scripts/unreal.ps1 generate-region
The data comes from `uv run python -m tools.site_pipeline.region`. The assets are git-ignored.
"""

import os
import unreal

FOLDER = "/Game/Generated/Region"

root = os.path.abspath(os.path.join(unreal.Paths.project_dir(), "..", ".."))
data = os.path.join(root, "sites", "_region", "south-france")
for name in ("region.json", "region_photo.png"):
    if not os.path.isfile(os.path.join(data, name)):
        raise FileNotFoundError(f"{name}: run `uv run python -m tools.site_pipeline.region` first")

task = unreal.AssetImportTask()
task.set_editor_property("automated", True)
task.set_editor_property("destination_name", "T_RegionPhoto")
task.set_editor_property("destination_path", FOLDER)
task.set_editor_property("filename", os.path.join(data, "region_photo.png"))
task.set_editor_property("replace_existing", True)
task.set_editor_property("save", False)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
photo = f"{FOLDER}/T_RegionPhoto"
texture = unreal.EditorAssetLibrary.load_asset(photo)
if texture is None:
    raise RuntimeError("Failed to import the photo of the region")
texture.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
texture.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
unreal.EditorAssetLibrary.save_asset(photo, only_if_is_dirty=False)

mesh = unreal.WindSimEditorLibrary.build_region_map(
    os.path.join(data, "region.json"), photo, f"{FOLDER}/SM_SouthFrance"
)
if mesh is None:
    raise RuntimeError("Failed to build the relief of the region")
unreal.log("Successfully generated the region map")
