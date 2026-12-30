"""Make a packaged game stand on its own, for a machine without the repository (P4-B4).

Usage (called by `scripts/unreal.ps1 package -Standalone`):
    uv run python -m tools.release.stage --package build/standalone/Windows

Copies the scenarios, the generic equipment and what the game reads from each site next to the
game, adds the notices and the texts for the tester, then checks every file that came from here:
no commercial wing, no flight track, no path of this machine. The sites that `site_packs.json`
gives a chunk go to `packs/<id>` beside the game, with their Unreal files (ADR-0036).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import subprocess
import tempfile
from pathlib import Path

from tools.release import packs

REPO_ROOT = Path(__file__).resolve().parents[2]
TEXTS = Path(__file__).resolve().parent / "files"
SITES = (*packs.register()["base"], *packs.chunks())
# The scenario files of La Romaniere do not carry the full site id.
SCENARIO_PREFIX = {"romaniere-barres-rouges": "romaniere"}
WING = "generic-en-b-24"
STAGED_FOLDERS = ("scenarios", "equipment", "sites")
INDEX = "package.json"
GAME = "FreeFlightLab.exe"
OLD_GAME = "WindSimUE.exe"  # Its name until 2026-12-29 (ADR-0035)
SCHEMA = "windsim-standalone"
NOTICES = (
    "LICENSE.txt",
    "LICENSE-DATA.txt",
    "LISEZ-MOI.txt",
    "COMPTE-RENDU.txt",
    "LANCER-EN-VR.bat",
    "ATTRIBUTIONS.txt",
)

REQUIRED = (
    "manifest.json",
    "landcover/vegetation_instances.csv",
    "thermal/thermals.json",
    "wind/library.json",
    "sports/paragliding/overlay.json",
    "sports/paragliding/routes.json",
)
# No wind has been computed over the relief of these sites: the game blows a uniform wind there.
WITHOUT_WIND = ("moustiers-verdon", "aiguines-verdon")
REQUIRED_FAR = (
    "terrain/far_meta.json",
    "terrain/horizon.r16",
    "landcover/forest.bin",
)
OPTIONAL = ("terrain/lake.json", "terrain/landmarks.json")

COMMERCIAL = ("niviuk", "hiko")
TRACK_SUFFIXES = (".igc", ".kml", ".gpx")
TEXT_SUFFIXES = (".json", ".jsonl", ".txt", ".md", ".csv", ".ini")


def _json(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8"))


def _write_json(path: Path, value: object) -> None:
    text = json.dumps(value, indent=2, ensure_ascii=False)
    path.write_text(text + "\n", encoding="utf-8", newline="\n")


def is_commercial(value: object) -> bool:
    text = json.dumps(value, ensure_ascii=False).casefold()
    return any(word in text for word in COMMERCIAL)


def with_sidecar(name: str) -> list[str]:
    """A wind grid is read with the description beside it."""
    return [name, f"{name}.json"] if name.endswith(".wsgrid") else [name]


def site_files(site_dir: Path) -> list[str]:
    """What the game reads from a site, relative to its folder. Raises if something is missing."""
    names = list(REQUIRED)
    if site_dir.name in WITHOUT_WIND and not (site_dir / "wind/library.json").exists():
        names.remove("wind/library.json")
    if (site_dir / "terrain/far_meta.json").exists():
        names += REQUIRED_FAR
        names += [f"terrain/{p.name}" for p in sorted((site_dir / "terrain").glob("far_?_?.r16"))]
    names += [name for name in OPTIONAL if (site_dir / name).exists()]
    if (site_dir / "manifest.json").exists():
        tiles = _json(site_dir / "manifest.json")["layers"]["terrain"]["tiles"]
        names += [tile["file"] for tile in tiles]
    if (site_dir / "wind/library.json").exists():
        for case in _json(site_dir / "wind/library.json")["cases"]:
            names += with_sidecar(case["wsgrid"])
    names = sorted(set(names))
    missing = [name for name in names if not (site_dir / name).is_file()]
    if missing:
        raise FileNotFoundError(f"{site_dir.name} is not complete: {', '.join(missing)}")
    return names


def _copy(source: Path, target: Path) -> None:
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)


def _stage_equipment(root: Path, package: Path) -> None:
    catalog = _json(root / "equipment/paragliding/catalog.json")
    catalog["gliders"] = [g for g in catalog["gliders"] if not is_commercial(g)]
    catalog["default_glider_id"] = WING
    if WING not in [g["id"] for g in catalog["gliders"]]:
        raise ValueError(f"The catalog has no {WING}")
    for item in catalog["gliders"] + catalog["harnesses"]:
        _copy(root / item["file"], package / item["file"])
    _write_json(package / "equipment/paragliding/catalog.json", catalog)


def _stage_scenarios(root: Path, package: Path, sites: tuple[str, ...]) -> None:
    for site in sites:
        for path in sorted((root / "scenarios").glob(f"{SCENARIO_PREFIX.get(site, site)}-*.json")):
            scenario = _json(path)
            manifest = scenario.get("site", {}).get("manifest", "")
            if manifest.startswith("tests/"):
                continue  # The synthetic site is for the tests of the repository
            for named in (manifest, scenario.get("wind", {}).get("wsgrid", "")):
                # A scenario may name a wind field that the library does not list.
                if named.startswith("sites/"):
                    for name in with_sidecar(named):
                        _copy(root / name, package / name)
            _copy(path, package / "scenarios" / path.name)


def _attributions(root: Path, sites: tuple[str, ...]) -> str:
    lines = [(TEXTS / "ATTRIBUTIONS.txt").read_text(encoding="utf-8").rstrip(), "", "Sites", ""]
    for site in sites:
        for source in _json(root / "sites" / site / "manifest.json")["layers"]["terrain"].get(
            "sources", []
        ):
            lines.append(f"- {site}: {source['dataset']}, {source['acquired'][:10]}.")
            lines.append(f"  {source['licence']}")
    return "\n".join(lines) + "\n"


def audit(package: Path, files: list[Path], private_words: tuple[str, ...]) -> list[str]:
    """Problems in the files that this tool wrote. Empty when the package may leave the machine."""
    problems = []
    words = tuple(w.casefold() for w in (*COMMERCIAL, *private_words) if w)
    for path in files:
        name = path.relative_to(package).as_posix()
        if path.suffix.casefold() in TRACK_SUFFIXES:
            problems.append(f"{name}: flight track")
        for word in words:
            if word in name.casefold():
                problems.append(f"{name}: name holds '{word}'")
        if path.suffix.casefold() in TEXT_SUFFIXES:
            text = path.read_text(encoding="utf-8", errors="replace").casefold()
            text = text.replace("\\\\", "\\").replace("\\", "/")
            for word in words:
                if word.replace("\\", "/") in text:
                    problems.append(f"{name}: text holds '{word}'")
    return problems


def machine_words(root: Path) -> tuple[str, ...]:
    """Paths of this machine that must not leave it."""
    return (str(root), str(Path.home()), "windsim\\private", "windsim/private")


def _commit(root: Path) -> str:
    out = subprocess.run(
        ["git", "describe", "--always", "--dirty"], cwd=root, capture_output=True, text=True
    )
    return out.stdout.strip() or "unknown"


def unopened(package: Path, cli: Path) -> list[str]:
    """Scenarios that the simulation cannot open with the files of the package alone."""
    failed = []
    for path in sorted((package / "scenarios").glob("*.json")):
        scenario = _json(path) | {"commands": []}
        header = {"schema": "windsim-flight-trace", "version": 1, "scenario": scenario}
        # An empty flight: the scenario opens, and no state is compared (exit code 2).
        with tempfile.TemporaryDirectory() as folder:
            trace = Path(folder) / "trace.jsonl"
            trace.write_text(json.dumps(header, separators=(",", ":")) + "\n", encoding="utf-8")
            out = subprocess.run(
                [str(cli), "trace", "--file", str(trace), "--root", str(package)],
                capture_output=True,
                text=True,
                cwd=folder,
            )
        if out.returncode != 2:
            failed.append(f"{path.name}: {out.stderr.strip()}")
    return failed


def _digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def _previous_files(package: Path) -> dict[str, str]:
    """Only reuse an untouched WindSim staging area. Never remove a directory tree."""
    for saved in (package / "WindSimUE/Saved", package / "Saved"):
        if saved.exists():
            raise FileExistsError(f"Used game folder {saved}. Choose a fresh -ArchiveDir.")
    marker = package / INDEX
    if marker.is_symlink() or marker.is_junction():
        raise FileExistsError(marker)
    index = _json(marker) if marker.exists() else {}
    if marker.exists() and (
        not isinstance(index, dict)
        or index.get("schema") != SCHEMA
        or index.get("schema_version") != 1
        or not isinstance(index.get("files"), dict)
    ):
        raise FileExistsError(f"Unrecognized {marker}. Choose a fresh -ArchiveDir.")
    files = index.get("files", {})
    previous = {}
    for name in (*STAGED_FOLDERS, *NOTICES):
        entry = package / name
        if entry.is_symlink() or entry.is_junction():
            raise FileExistsError(entry)
        if not entry.exists():
            continue
        if not index or entry.is_dir() != (name in STAGED_FOLDERS):
            raise FileExistsError(f"Unmanaged path {entry}")
        paths = entry.rglob("*") if entry.is_dir() else [entry]
        for path in paths:
            if path.is_symlink() or path.is_junction():
                raise FileExistsError(path)
            if path.is_dir():
                continue
            key = path.relative_to(package).as_posix()
            if key not in files or files[key] != _digest(path):
                raise FileExistsError(f"Unknown or modified file {path}")
            previous[key] = files[key]
    return previous


def _incomplete(package: Path, files: dict[str, str]) -> None:
    _write_json(
        package / INDEX, {"schema": SCHEMA, "schema_version": 1, "complete": False, "files": files}
    )


def stage(
    package: Path,
    root: Path = REPO_ROOT,
    sites: tuple[str, ...] = SITES,
    *,
    cli: Path | None = None,
    chunks: dict[str, int] | None = None,
    engine: str = "",
) -> dict[str, object]:
    if not (package / GAME).is_file():
        raise FileNotFoundError(f"No packaged game in {package}")
    split = {s: c for s, c in (packs.chunks() if chunks is None else chunks).items() if s in sites}
    base = [site for site in sites if site not in split]
    if not base:
        raise ValueError("The base game needs a site")
    previous = _previous_files(package)
    # Everything is checked before the first change.
    folders = {site: package.parent / packs.FOLDER / site for site in split}
    old = {site: packs.checked(folder, _digest) for site, folder in folders.items()}
    paks = {site: packs.chunk_files(package, chunk) for site, chunk in split.items()}
    for site, found in paks.items():
        if not found and not (
            old[site] and packs.containers(folders[site] / packs.paks_folder(site))
        ):
            raise FileNotFoundError(
                f"The package has no Unreal files for {site} (chunk {split[site]})"
            )
    key = packs.compat(root, engine)
    _incomplete(package, previous)
    # Build beside the game so a failed copy, audit or replay leaves the last data intact.
    with tempfile.TemporaryDirectory(dir=package.parent, prefix="windsim-") as folder:
        candidate = Path(folder)
        everything = _stage_data(candidate, root, sites, cli)
        files = {n: d for n, d in everything.items() if packs.owner(n, split) is None}
        for site, folder_out in folders.items():
            own = {n: d for n, d in everything.items() if packs.owner(n, split) == site}
            info = {"chunk": split[site], "compat": key, "build": _commit(root)}
            _write_pack(site, folder_out, candidate, own, paks[site], old[site], info)
        for name in files:
            dest = package / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            (candidate / name).replace(dest)
        for name in previous.keys() - files.keys():
            (package / name).unlink()
        # A site that moved to a pack leaves empty folders, which the installer would create.
        for path in sorted((package / "sites").rglob("*"), reverse=True):
            if path.is_dir() and not any(path.iterdir()):
                path.rmdir()
    index = {
        "schema": SCHEMA,
        "schema_version": 1,
        "complete": True,
        "build": _commit(root),
        "compat": key,
        "sites": base,
        "files": files,
    }
    _write_json(package / INDEX, index)
    return index


def _write_pack(
    site: str,
    folder: Path,
    candidate: Path,
    files: dict[str, str],
    paks: list[Path],
    old: dict | None,
    info: dict,
) -> None:
    """Moves the data and the Unreal files of a site to its pack folder."""
    paks_folder = packs.paks_folder(site)
    before = dict(old["files"]) if old else {}
    index_path = folder / packs.index_name(site)
    # Without its index, an interrupted pack is refused by the next run and by the installer.
    index_path.unlink(missing_ok=True)
    if paks:
        moves = {f"{paks_folder}/{path.name}": path for path in paks}
        files = files | {name: _digest(path) for name, path in moves.items()}
    else:
        moves = {}  # The game was not packaged again: its Unreal files are already in the pack
        files = files | {n: d for n, d in before.items() if n.startswith(f"{paks_folder}/")}
    moves |= {name: candidate / name for name in files if not name.startswith(f"{paks_folder}/")}
    for name in before.keys() - files.keys():
        (folder / name).unlink()
    for name, source in moves.items():
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        source.replace(folder / name)
    index = {"schema": packs.SCHEMA, "schema_version": 1, "site": site, **info, "files": files}
    _write_json(index_path, index)


def prepare(package: Path) -> None:
    """Checks the destination before Unreal writes to it, and removes the old Unreal files.

    Unreal does not empty its archive folder. A pack file left there would be mounted with the new
    ones.
    """
    if not package.exists() or not any(package.iterdir()):
        return
    previous = _previous_files(package)
    if not (package / INDEX).exists() or not any(
        (package / name).is_file() for name in (GAME, OLD_GAME)
    ):
        raise FileExistsError(f"Choose a fresh -ArchiveDir instead of {package}")
    _incomplete(package, previous)
    for path in packs.containers(package / packs.PAKS):
        path.unlink()


def _stage_data(
    package: Path, root: Path, sites: tuple[str, ...], cli: Path | None
) -> dict[str, str]:
    listed = {site: site_files(root / "sites" / site) for site in sites}
    for site, names in listed.items():
        for name in names:
            _copy(root / "sites" / site / name, package / "sites" / site / name)
    _stage_equipment(root, package)
    _stage_scenarios(root, package, sites)
    written = [p for f in STAGED_FOLDERS for p in sorted((package / f).rglob("*")) if p.is_file()]
    for name in ("LICENSE", "LICENSE-DATA"):
        _copy(root / name, package / f"{name}.txt")
        written.append(package / f"{name}.txt")
    for name in ("LISEZ-MOI.txt", "COMPTE-RENDU.txt", "LANCER-EN-VR.bat"):
        _copy(TEXTS / name, package / name)
        written.append(package / name)
    for site in sites:
        # A pack carries its own credits. The base has those of every site.
        credit = package / "sites" / site / "ATTRIBUTIONS.txt"
        credit.write_text(_attributions(root, (site,)), encoding="utf-8", newline="\n")
        written.append(credit)
    credit = package / "ATTRIBUTIONS.txt"
    credit.write_text(_attributions(root, sites), encoding="utf-8", newline="\n")
    written.append(credit)

    files = {p.relative_to(package).as_posix(): _digest(p) for p in written}
    problems = audit(package, written, machine_words(root))
    if problems:
        raise ValueError("The package must not leave this machine:\n  " + "\n  ".join(problems))
    if cli is not None:
        failed = unopened(package, cli)
        if failed:
            raise ValueError("Scenarios that do not open:\n  " + "\n  ".join(failed))
    return files


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", type=Path, required=True)
    parser.add_argument("--cli", type=Path, help="windsim-cli.exe that opens every scenario")
    parser.add_argument(
        "--prepare-archive",
        action="store_true",
        help="Check the destination before Unreal writes to it",
    )
    args = parser.parse_args()
    package = args.package.resolve()
    if args.prepare_archive:
        prepare(package)
        return
    cli = args.cli.resolve() if args.cli else None
    index = stage(package, cli=cli, engine=packs.engine_build())
    print(f"Standalone package {index['build']}: {len(index['files'])} files added")
    for folder in (package, *(package.parent / packs.FOLDER / site for site in packs.chunks())):
        size = sum(p.stat().st_size for p in folder.rglob("*") if p.is_file())
        print(f"  {folder.name}: {size / 1e9:.2f} GB")


if __name__ == "__main__":
    main()
