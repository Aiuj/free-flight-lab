"""Generate PBR equipment materials under /Game/Generated/Equipment/ without rebuilding terrain."""

import unreal


def main() -> None:
    if not unreal.WindSimEditorLibrary.generate_equipment_materials():
        raise RuntimeError("Failed to generate PBR equipment materials")
    unreal.log("WindSimUE: Equipment materials generated cleanly")


if __name__ == "__main__":
    main()
