"""Import a folder of IGC tracks for one site, with a quality report (P3T-A3).

Usage:
    uv run python -m tools.igc.batch --site romaniere-barres-rouges

Reads `%WINDSIM_PRIVATE%/tracks/<site>/`. One subfolder per pilot is best: it is what tells pilots
apart. Without subfolders the pilot name in the file is used. Only counts are printed. The report
names files, so it is written to `%WINDSIM_PRIVATE%/reports/<site>/` and nowhere else.
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import os
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

from tools.igc.parser import IgcTrack, group_multi_device_flights, parse_igc_file
from tools.site_pipeline.site_def import DEFAULT_SITE_ID
from tools.site_pipeline.terrain import TerrainProvider

REPO_ROOT = Path(__file__).resolve().parents[2]
MIN_FIXES = 60
MIN_SHARE_IN_SITE = 0.05
MAX_FIX_INTERVAL_S = 5.0  # Slower than this a circle has too few points


@dataclass(frozen=True)
class Flight:
    """One flight in the site frame. Carries no name, file or device."""

    flight: int
    pilot: int
    date: dt.date
    utc_s: np.ndarray  # Seconds since 00:00 UTC of the flight date
    x_m: np.ndarray
    y_m: np.ndarray
    z_m: np.ndarray


@dataclass
class ImportResult:
    flights: list[Flight] = field(default_factory=list)
    accepted: list[dict[str, object]] = field(default_factory=list)  # Names files: private
    rejected: list[dict[str, str]] = field(default_factory=list)  # Names files: private

    def summary(self) -> dict[str, object]:
        """Counts only, safe to print."""
        return {
            "files": len(self.accepted) + len(self.rejected),
            "flights": len(self.flights),
            "pilots": len({f.pilot for f in self.flights}),
            "days": len({f.date for f in self.flights}),
            "rejected": dict(sorted(Counter(r["reason"] for r in self.rejected).items())),
        }


def private_root() -> Path:
    return Path(os.environ.get("WINDSIM_PRIVATE", r"D:\windsim\private"))


def require_outside_repo(path: Path) -> Path:
    """Anything derived from private tracks stays out of the repository (AGENTS.md section 7)."""
    resolved = path.resolve()
    if resolved.is_relative_to(REPO_ROOT):
        raise ValueError("Private results must be written outside the repository")
    return resolved


def _pilot_key(path: Path, root: Path, track: IgcTrack) -> str:
    parts = path.relative_to(root).parts
    if len(parts) > 1:
        return "folder:" + parts[0].casefold()
    for key, value in track.headers.items():
        if key.startswith("PLT") and value.strip():
            return "name:" + " ".join(value.casefold().split())
    return "unknown"  # All unnamed files count as one pilot, never as several


def _to_site(track: IgcTrack, terrain: TerrainProvider) -> tuple[np.ndarray, ...] | str:
    fixes = track.valid_fixes()
    if len(fixes) < MIN_FIXES:
        return "too_few_fixes"
    if not (track.gnss_alt_available or track.pressure_alt_available):
        return "no_altitude"
    t = np.array([f.time_s for f in fixes])
    if np.any(np.diff(t) < 0.0):
        return "time_goes_back"
    keep = np.concatenate([[True], np.diff(t) > 0.0])
    if float(np.median(np.diff(t[keep]))) > MAX_FIX_INTERVAL_S:
        return "too_slow_logging"
    # Pressure altitude is smoother. Its offset is taken from the terrain below.
    use_pressure = track.pressure_alt_available
    z = np.array([float((f.pressure_alt_m if use_pressure else f.gnss_alt_m) or 0) for f in fixes])
    x, y, _ = terrain.frame.wgs84_to_local_array(
        np.array([f.lat_deg for f in fixes]), np.array([f.lon_deg for f in fixes])
    )
    t, x, y, z = t[keep], x[keep], y[keep], z[keep]
    inside = (
        (x >= terrain.x_min) & (x <= terrain.x_max) & (y >= terrain.y_min) & (y <= terrain.y_max)
    )
    if inside.mean() < MIN_SHARE_IN_SITE:
        return "outside_site"
    offset = _ground_offset(t, x, y, z, inside, terrain)
    if offset is None:
        return "altitude_not_verifiable"
    return t, x, y, z + offset


def _ground_offset(t, x, y, z, inside, terrain: TerrainProvider) -> float | None:
    """Altitude correction from an end of the track where the pilot stands on the ground."""
    for end in (-1, 0):
        near = np.abs(t - t[end]) <= 10.0
        span = float(np.ptp(t[near]))
        if span <= 0.0 or not inside[end]:
            continue
        moved = float(np.hypot(np.ptp(x[near]), np.ptp(y[near])))
        if moved / span < 2.0 or moved < 15.0:
            return terrain.sample(float(x[end]), float(y[end])).height_m - float(z[end])
    return None


def import_folder(folder: Path, terrain: TerrainProvider) -> ImportResult:
    """Import every IGC file below `folder`. The result does not depend on the listing order."""
    result = ImportResult()
    paths = sorted(
        (p for p in folder.rglob("*") if p.is_file() and p.suffix.casefold() == ".igc"),
        key=lambda p: p.relative_to(folder).as_posix(),
    )
    seen: dict[str, str] = {}
    by_day: dict[tuple[str, dt.date], list[tuple[str, IgcTrack, tuple[np.ndarray, ...]]]] = {}
    for path in paths:
        name = path.relative_to(folder).as_posix()

        def reject(reason: str, detail: str = "", *, file: str = name) -> None:
            result.rejected.append({"file": file, "reason": reason, "detail": detail})

        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        if digest in seen:
            reject("same_file_twice", seen[digest])
            continue
        seen[digest] = name
        track = parse_igc_file(path)
        if not track.fixes:
            reject("no_fixes")
            continue
        if track.flight_date is None:
            reject("no_date")
            continue
        placed = _to_site(track, terrain)
        if isinstance(placed, str):
            reject(placed)
            continue
        track.source_name = name
        by_day.setdefault((_pilot_key(path, folder, track), track.flight_date), []).append(
            (name, track, placed)
        )

    pilots = {key: i + 1 for i, key in enumerate(sorted({pilot for pilot, _ in by_day}))}
    for (pilot, date), entries in sorted(by_day.items(), key=lambda e: (e[0][1], e[0][0])):
        data = {name: placed for name, _, placed in entries}
        for group in group_multi_device_flights([t for _, t, _ in entries]):
            # Several devices on one flight count once. Keep the most detailed track.
            best = max(group.tracks, key=lambda g: (len(g.fixes), g.source_name))
            for other in group.tracks:
                if other is not best:
                    result.rejected.append(
                        {
                            "file": other.source_name,
                            "reason": "same_flight_other_device",
                            "detail": best.source_name,
                        }
                    )
            number = len(result.flights) + 1
            t, x, y, z = data[best.source_name]
            result.flights.append(Flight(number, pilots[pilot], date, t, x, y, z))
            result.accepted.append(
                {
                    "file": best.source_name,
                    "flight": number,
                    "pilot": pilots[pilot],
                    "date": date.isoformat(),
                    "duration_s": round(float(t[-1] - t[0])),
                    "warnings": sorted(best.flags),
                }
            )
    result.rejected.sort(key=lambda r: r["file"])
    return result


def write_private_report(result: ImportResult, path: Path) -> Path:
    target = require_outside_repo(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    body = {
        "summary": result.summary(),
        "accepted": result.accepted,
        "rejected": result.rejected,
    }
    target.write_text(json.dumps(body, indent=2) + "\n", encoding="utf-8")
    return target


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Import the private IGC tracks of a site")
    parser.add_argument("--site", default=DEFAULT_SITE_ID)
    parser.add_argument("--site-dir", type=Path, help="Site package, default sites/<site>")
    parser.add_argument("--tracks", type=Path, help="Default %%WINDSIM_PRIVATE%%/tracks/<site>")
    parser.add_argument("--report", type=Path, help="Default in %%WINDSIM_PRIVATE%%/reports/<site>")
    args = parser.parse_args(argv)
    folder = args.tracks or private_root() / "tracks" / args.site
    if not folder.is_dir():
        print(f"No track folder for {args.site}. Create tracks\\{args.site} in WINDSIM_PRIVATE.")
        return 1
    terrain = TerrainProvider.from_site_dir(args.site_dir or REPO_ROOT / "sites" / args.site)
    result = import_folder(folder, terrain)
    report = args.report or private_root() / "reports" / args.site / "igc-import.json"
    write_private_report(result, report)
    print(json.dumps(result.summary(), indent=2))
    print("Details, with file names, are in the private report folder.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
