"""Build the Windows installer and the site packs from a standalone package (P4-B6, P4-B16).

Usage (called by `scripts/unreal.ps1 installer`):
    uv run python -m tools.release.installer --package build/standalone/Windows

The package must be complete and its staged files unchanged since `tools.release.stage` checked
them. The `Saved` folders of a package that was played are left out.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from tools.link_card import build as link_card
from tools.release import packs, stage

SCRIPT = Path(__file__).resolve().parent / "installer.iss"
VERSION = "0.1.0-alpha"
CARD = "link-card"  # Images of the entry in the Meta Horizon Link library
STEAM_GRID = "steam-grid"  # Custom cover/hero/logo images for the Steam library
VERSION_PATTERN = re.compile(r"(\d+)\.(\d+)\.(\d+)(-[0-9A-Za-z.]+)?")


def check(package: Path) -> dict:
    """The index of a package that may be distributed. Raises otherwise."""
    index_path = package / stage.INDEX
    if not (package / stage.GAME).is_file() or not index_path.is_file():
        raise FileNotFoundError(f"No standalone package in {package}")
    index = stage._json(index_path)
    if index.get("schema") != stage.SCHEMA or index.get("complete") is not True:
        raise ValueError(f"{package} is not a complete standalone package")
    files = index["files"]
    for name, digest in files.items():
        path = package / name
        if not path.is_file() or stage._digest(path) != digest:
            raise ValueError(f"Missing or modified since the check: {name}")
    # A file added by hand to a staged folder would be shipped without having been audited.
    for folder in stage.STAGED_FOLDERS:
        for path in (package / folder).rglob("*"):
            name = path.relative_to(package).as_posix()
            if path.is_file() and name not in files:
                raise ValueError(f"Unknown file in the package: {name}")
    return index


def check_packs(package: Path, base: dict) -> dict[str, dict]:
    """The indexes of the packs that belong to this game. Raises when one is missing or differs."""
    found = {}
    for site in packs.chunks():
        index = packs.checked(package.parent / packs.FOLDER / site, stage._digest)
        if index is None:
            raise FileNotFoundError(
                f"No pack for {site}: run scripts/unreal.ps1 package -Standalone"
            )
        if (index["compat"], index["build"]) != (base["compat"], base["build"]):
            raise ValueError(f"The pack of {site} was not made with this game")
        found[site] = index
    return found


def write_packs(package: Path, output: Path, key: str) -> dict:
    """Makes one archive for each site, in a folder named after its release, and the catalog.

    The game downloads from the address in the catalog and checks the digest that is there, so the
    catalog must come with the installer and an archive must never change once it is published.
    """
    folder = output / packs.tag(key)
    folder.mkdir(parents=True, exist_ok=True)

    def one(site: str) -> dict:
        source = package.parent / packs.FOLDER / site
        made = folder / f"{site}.zip"
        packs.archive(source, made)
        digest = stage._digest(made)
        for old in folder.glob(f"{site}-????????.zip"):
            old.unlink()  # Made by an earlier run: only the files of this catalog are published
        target = made.replace(folder / f"{site}-{digest[:8]}.zip")
        return {
            "url": f"{packs.RELEASES}/{packs.tag(key)}/{target.name}",
            "size_bytes": target.stat().st_size,
            "installed_bytes": sum(p.stat().st_size for p in source.rglob("*") if p.is_file()),
            "sha256": digest,
            "meta": stage._json(source / "sites" / site / "terrain/far_meta.json"),
        }

    with ThreadPoolExecutor() as pool:  # zlib compresses outside the lock of Python
        rows = list(pool.map(one, packs.chunks()))
    catalog = {"schema": packs.CATALOG_SCHEMA, "schema_version": 1, "compat": key, "sites": rows}
    stage._write_json(output / packs.CATALOG, catalog)
    return catalog


def numeric_version(version: str) -> str:
    match = VERSION_PATTERN.fullmatch(version)
    if not match:
        raise ValueError(f"Version must look like 1.2.3 or 1.2.3-alpha, not {version!r}")
    return ".".join(match.group(1, 2, 3))


def find_compiler() -> Path:
    named = os.environ.get("WINDSIM_ISCC")
    candidates = [Path(named)] if named else []
    for variable, folder in (("LOCALAPPDATA", "Programs"), ("ProgramFiles(x86)", "")):
        if os.environ.get(variable):
            candidates.append(Path(os.environ[variable]) / folder / "Inno Setup 6/ISCC.exe")
    for path in candidates:
        if path.is_file():
            return path
    raise FileNotFoundError("Inno Setup 6 not found: see docs/setup/local-setup.md")


def command(compiler: Path, package: Path, output: Path, version: str, compat: str) -> list[str]:
    return [
        str(compiler),
        "/Qp",
        f"/DPackageDir={package}",
        f"/DCardDir={output / CARD}",
        f"/DSteamGridDir={output / STEAM_GRID}",
        f"/DOutputDir={output}",
        f"/DAppVersion={version}",
        f"/DNumericVersion={numeric_version(version)}",
        f"/DCompat={compat}",
        f"/DSitesCatalog={output / packs.CATALOG}",
        str(SCRIPT),
    ]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", type=Path, required=True)
    parser.add_argument("--output", type=Path, default=stage.REPO_ROOT / "build/installer")
    parser.add_argument("--version", default=VERSION)
    args = parser.parse_args()
    package, output = args.package.resolve(), args.output.resolve()
    numeric_version(args.version)
    index = check(package)
    check_packs(package, index)
    output.mkdir(parents=True, exist_ok=True)
    link_card.build(output / CARD)
    link_card.build_steam_grid(output / STEAM_GRID)
    catalog = write_packs(package, output, index["compat"])  # The installer holds the catalog
    subprocess.run(
        command(find_compiler(), package, output, args.version, index["compat"]), check=True
    )
    print(f"Files of the release {packs.tag(index['compat'])}:")
    for row in catalog["sites"]:
        print(f"  {row['url'].rpartition('/')[2]}, {row['size_bytes'] / 1e9:.2f} GB")
    setup = output / f"FreeFlightLab-{args.version}-win64-setup.exe"
    print(f"Installer of build {index['build']}: {setup}")
    print(f"{setup.stat().st_size / 1e9:.2f} GB, SHA-256 {stage._digest(setup)}")


if __name__ == "__main__":
    main()
