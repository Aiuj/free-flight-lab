"""Generate the MetaHuman-bodied pilots under /Game/Generated/Pilot (local, git-ignored).

Runs offline: it creates MetaHuman bodies with the plugin bundled in UE 5.8 and exports their
geometry. It uses no Epic account and no cloud service. The head is covered by the helmet.
Run it through `scripts/unreal.ps1 generate-pilot`, which enables the plugin for this run only.
"""

import unreal

WORK_DIR = "/Game/WindSimPilotWork"  # never saved to disk

# Body measurements in cm, or shape sliders (in UE 5.8 MetaHuman, Masculine/Feminine is negative=Male, positive=Female).
PILOTS = {
    False: {"Height": 179.0, "Masculine/Feminine": -0.9, "Muscularity": 0.25},
    True: {"Height": 168.0, "Masculine/Feminine": 0.9, "Muscularity": 0.1},
}


def export_body(name: str, measurements: dict) -> unreal.SkeletalMesh:
    character = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name,
        WORK_DIR,
        unreal.MetaHumanCharacter,
        unreal.new_object(type=unreal.MetaHumanCharacterFactoryNew),
    )
    subsystem = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
    if not subsystem.try_add_object_to_edit(character):
        raise RuntimeError(f"Cannot edit {name}")
    try:
        constraints = subsystem.get_body_constraints(character)
        for constraint in constraints:
            cname = str(constraint.name)
            if cname in measurements:
                val = measurements[cname]
                # Clamp to the constraint's actual range (some UE versions use 0..1 instead of -1..1)
                if cname == "Masculine/Feminine":
                    cmin = float(getattr(constraint, "min_measurement", -1.0))
                    cmax = float(getattr(constraint, "max_measurement", 1.0))
                    val = cmin + (0.05 if val < 0 else 0.95) * (cmax - cmin)
                    unreal.log(f"WindSimUE: {name} Masculine/Feminine range [{cmin}, {cmax}] -> {val}")
                constraint.is_active = True
                constraint.target_measurement = val
        subsystem.set_body_constraints(character, constraints)
        subsystem.commit_body_state(character)

        params = unreal.MetaHumanGeometryExportParams()
        params.project_path = WORK_DIR
        params.head_skeletal_mesh = False
        params.body_skeletal_mesh = True
        params.full_body_skeletal_mesh = False
        unreal.MetaHumanCharacterExportBlueprintLibrary.export_geometry(character, params)
    finally:
        subsystem.remove_object_to_edit(character)
    body = unreal.load_asset(f"{WORK_DIR}/{name}_Body")
    if body is None:
        raise RuntimeError(f"MetaHuman body export failed for {name}")
    return body


for female, shape in PILOTS.items():
    mesh = export_body("PilotFemale" if female else "PilotMale", shape)
    if not unreal.WindSimEditorLibrary.create_suited_pilot(mesh, female):
        raise RuntimeError("Failed to create the suited pilot")
unreal.log("WindSimUE: Successfully generated the pilots")
