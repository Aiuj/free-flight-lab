"""Site packs: what the game needs for one site, apart from the base game (P4-B16, ADR-0036).

A pack is a folder with the layout of the installed game, so that installing it is a plain copy:

    sites/<id>/                               site data, and pack.json that describes the pack
    scenarios/<id>-*.json
    WindSimUE/Content/Paks/sites/<id>/        Unreal level and assets (pak, ucas, utoc)

`site_packs.json` gives each site its Unreal chunk. The cook reads the same file
(WindSimAssetManager.cpp). `tools.release.stage` makes the folders, `tools.release.installer` the
archives.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import zipfile
from pathlib import Path

REGISTER = Path(__file__).resolve().parent / "site_packs.json"
SCHEMA = "windsim-site-pack"
CATALOG_SCHEMA = "windsim-site-pack-catalog"
CATALOG = "catalog.json"  # Installed in the folder `sites` of the game
RELEASES = "https://github.com/Aiuj/free-flight-lab/releases/download"
FOLDER = "packs"  # Beside the folder of the base game
PAKS = "WindSimUE/Content/Paks"
CONTAINERS = (".pak", ".ucas", ".utoc")


def register(path: Path = REGISTER) -> dict:
    """The register, checked: a wrong chunk would put a site in the wrong file."""
    value = json.loads(path.read_text(encoding="utf-8"))
    chunks = [p["chunk"] for p in value["packs"]]
    sites = [*value["base"], *(p["site"] for p in value["packs"])]
    if len(set(chunks)) != len(chunks) or min(chunks, default=1) < 1:
        raise ValueError(f"{path.name}: every pack needs its own chunk, above 0")
    if len(set(sites)) != len(sites):
        raise ValueError(f"{path.name}: a site is listed twice")
    return value


def chunks() -> dict[str, int]:
    return {p["site"]: p["chunk"] for p in register()["packs"]}


def engine_build() -> str:
    """Version of the engine that cooks the packs."""
    folder = os.environ.get("WINDSIM_UE_DIR", r"C:\Program Files\Epic Games\UE_5.8")
    path = Path(folder) / "Engine/Build/Build.version"
    v = json.loads(path.read_text(encoding="utf-8"))
    return "{MajorVersion}.{MinorVersion}.{PatchVersion}-{Changelist}".format(**v)


def _layout(header: str) -> str:
    """Declarations that decide how Unreal stores an object, without comments and spacing."""
    header = re.sub(r"//[^\n]*|/\*.*?\*/", "", header, flags=re.DOTALL)
    found = re.findall(
        r"UENUM\s*\(.*?\}\s*;|(?:UCLASS|USTRUCT)\s*\(.*?\{|UPROPERTY\s*\(.*?;", header, re.DOTALL
    )
    return "\n".join(re.sub(r"\s+", " ", text) for text in found)


def compat(root: Path, engine: str) -> str:
    """Key that a pack shares with the games that can read it.

    Cooked levels hold no field names: a pack made for other classes, another engine or other
    render settings may crash the game instead of failing cleanly. `format` in the register covers
    what this cannot see: a moved shared asset, or a new layout of the site data.
    """
    project = root / "unreal/WindSimUE"
    digest = hashlib.sha256(f"{register()['format']}\n{engine}\n".encode())
    for path in sorted((project / "Source").rglob("*.h")):
        layout = _layout(path.read_text(encoding="utf-8-sig"))
        if layout:
            digest.update(f"{path.name}\n{layout}\n".encode())
    settings = project / "Config/DefaultEngine.ini"
    if settings.is_file():
        digest.update("\n".join(settings.read_text(encoding="utf-8-sig").splitlines()).encode())
    return digest.hexdigest()[:16]


def index_name(site: str) -> str:
    return f"sites/{site}/pack.json"


def paks_folder(site: str) -> str:
    return f"{PAKS}/sites/{site}"


def owner(name: str, sites: dict[str, int]) -> str | None:
    """The pack that a file of the staged data belongs to. None for the base game."""
    for site in sites:
        if name.startswith((f"sites/{site}/", f"scenarios/{site}-")):
            return site
    return None


def containers(folder: Path) -> list[Path]:
    """Files that Unreal mounts at the start, without those of the sub-folders."""
    if not folder.is_dir():
        return []
    return sorted(p for p in folder.iterdir() if p.is_file() and p.suffix in CONTAINERS)


def chunk_files(package: Path, chunk: int) -> list[Path]:
    """The files of a chunk where Unreal leaves them. All three kinds, or none."""
    found = [
        p
        for p in containers(package / PAKS)
        if re.match(rf"pakchunk{chunk}(?!\d)", p.name) is not None
    ]
    if found and {p.suffix for p in found} != set(CONTAINERS):
        raise FileNotFoundError(f"Chunk {chunk} is not complete: {[p.name for p in found]}")
    return found


def checked(folder: Path, digest) -> dict | None:
    """The index of a pack folder whose files are all as `stage` left them. None without a pack."""
    if not folder.exists() or not any(folder.iterdir()):
        return None
    path = folder / index_name(folder.name)
    index = json.loads(path.read_text(encoding="utf-8")) if path.is_file() else {}
    if index.get("schema") != SCHEMA or index.get("site") != folder.name:
        raise FileExistsError(f"{folder} is not a site pack")
    present = {p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file()}
    present.discard(index_name(folder.name))
    if present != set(index["files"]):
        raise FileExistsError(f"Unknown or missing files in {folder}")
    for name, value in index["files"].items():
        if digest(folder / name) != value:
            raise FileExistsError(f"Modified file {folder / name}")
    return index


def tag(key: str) -> str:
    """Release that holds the sites of every game with this key. Its files are never replaced."""
    return f"sites-{key}"


def archive(folder: Path, target: Path) -> None:
    """One file for a site. Unpacked over the installed game, it adds the site.

    The same content always gives the same file, so an unchanged site is not published again. For
    that, the archive leaves out the commit that `pack.json` holds.
    """
    partial = target.with_suffix(".partial")
    with zipfile.ZipFile(partial, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as out:
        for path in sorted(folder.rglob("*")):
            if path.is_file():
                info = zipfile.ZipInfo(path.relative_to(folder).as_posix())
                info.compress_type = zipfile.ZIP_DEFLATED
                if info.filename == index_name(folder.name):
                    index = json.loads(path.read_text(encoding="utf-8"))
                    index.pop("build", None)
                    out.writestr(info, json.dumps(index, indent=2) + "\n")
                    continue
                info.file_size = path.stat().st_size
                with path.open("rb") as source, out.open(info, "w") as packed:
                    shutil.copyfileobj(source, packed, 1 << 20)
    partial.replace(target)
