"""IGC flight track parser, validator, and multi-device flight grouper (P0 E4, §6.3).

Design rules:
- Keeps pressure altitude and GNSS altitude as separate channels.
- Never crashes on malformed lines or invalid G security records; records structured warnings.
- Detects: V validity flags, time gaps, position jumps, UTC midnight rollover,
  missing/zero pressure or GNSS altitude, and multi-device overlapping flights.
"""

from __future__ import annotations

import datetime as dt
import math
import re
from dataclasses import dataclass, field
from pathlib import Path

from tools.site_pipeline.frames import SiteFrame


@dataclass(frozen=True)
class IgcExtensionDef:
    """B-record extension declared by an I record (1-based inclusive indices)."""

    start_col: int
    end_col: int
    code: str


@dataclass(frozen=True)
class IgcFix:
    """Single B-record fix with separate pressure and GNSS altitude channels."""

    line_no: int
    time_s: float  # monotonic seconds since start of flight date (handles UTC midnight rollover)
    utc_time: dt.time
    day_offset: int
    lat_deg: float
    lon_deg: float
    validity: str  # 'A' (3D valid) or 'V' (2D / invalid)
    pressure_alt_m: int | None
    gnss_alt_m: int | None
    extensions: dict[str, str] = field(default_factory=dict)
    flags: tuple[str, ...] = ()


@dataclass(frozen=True)
class IgcWarning:
    """Structured non-fatal parser/validator warning."""

    code: str
    message: str
    line_no: int | None = None


@dataclass
class IgcTrack:
    """Parsed IGC flight track with validation summary."""

    source_name: str
    manufacturer_id: str = ""
    logger_id: str = ""
    flight_date: dt.date | None = None
    headers: dict[str, str] = field(default_factory=dict)
    extensions: list[IgcExtensionDef] = field(default_factory=list)
    fixes: list[IgcFix] = field(default_factory=list)
    security_records: list[str] = field(default_factory=list)
    warnings: list[IgcWarning] = field(default_factory=list)
    flags: set[str] = field(default_factory=set)
    midnight_rollovers: int = 0
    pressure_alt_available: bool = False
    gnss_alt_available: bool = False

    def valid_fixes(self) -> list[IgcFix]:
        return [f for f in self.fixes if f.validity == "A" and "position_jump" not in f.flags]


def _parse_lat(raw: str) -> float:
    # DDMMmmmN or S (8 chars)
    if len(raw) != 8 or raw[7] not in ("N", "S") or not raw[:7].isdigit():
        raise ValueError(f"Invalid IGC latitude: {raw!r}")
    deg = int(raw[0:2])
    minutes = int(raw[2:4]) + int(raw[4:7]) / 1000.0
    if deg > 90 or minutes >= 60.0:
        raise ValueError(f"Out-of-range IGC latitude: {raw!r}")
    val = deg + minutes / 60.0
    return -val if raw[7] == "S" else val


def _parse_lon(raw: str) -> float:
    # DDDMMmmmE or W (9 chars)
    if len(raw) != 9 or raw[8] not in ("E", "W") or not raw[:8].isdigit():
        raise ValueError(f"Invalid IGC longitude: {raw!r}")
    deg = int(raw[0:3])
    minutes = int(raw[3:5]) + int(raw[5:8]) / 1000.0
    if deg > 180 or minutes >= 60.0:
        raise ValueError(f"Out-of-range IGC longitude: {raw!r}")
    val = deg + minutes / 60.0
    return -val if raw[8] == "W" else val


def _parse_alt(raw: str) -> int:
    # 5 chars, may have leading '-' for negative altitudes
    if len(raw) != 5:
        raise ValueError(f"Invalid IGC altitude: {raw!r}")
    return int(raw)


def _haversine_m(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    r = 6371000.0
    p1 = math.radians(lat1)
    p2 = math.radians(lat2)
    dp = p2 - p1
    dl = math.radians(lon2 - lon1)
    a = math.sin(dp * 0.5) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl * 0.5) ** 2
    return 2.0 * r * math.asin(min(1.0, math.sqrt(a)))


def _parse_h_date(line: str) -> dt.date | None:
    # Handles HFDTE150526 and HFDTEDATE:150526,01
    m = re.search(r"(\d{6})", line[5:])
    if not m:
        return None
    ddmmyy = m.group(1)
    day = int(ddmmyy[0:2])
    month = int(ddmmyy[2:4])
    year = 2000 + int(ddmmyy[4:6])
    try:
        return dt.date(year, month, day)
    except ValueError:
        return None


def parse_igc_text(
    text: str,
    source_name: str = "<memory>",
    *,
    max_gap_s: float = 15.0,
    max_ground_speed_ms: float = 50.0,
) -> IgcTrack:
    """Parse and validate an IGC file string."""
    track = IgcTrack(source_name=source_name)

    day_offset = 0
    prev_raw_sec: int | None = None
    prev_fix: IgcFix | None = None

    for line_no, raw_line in enumerate(text.splitlines(), start=1):
        line = raw_line.strip()
        if not line:
            continue
        rec_type = line[0]

        if rec_type == "A":
            if len(line) < 7:
                track.warnings.append(
                    IgcWarning("malformed_line", f"Short A record: {line!r}", line_no)
                )
                track.flags.add("malformed_line")
            else:
                track.manufacturer_id = line[1:4]
                track.logger_id = line[4:7]

        elif rec_type == "H":
            if len(line) < 5:
                track.warnings.append(
                    IgcWarning("malformed_line", f"Short H record: {line!r}", line_no)
                )
                track.flags.add("malformed_line")
                continue
            code = line[2:5]
            if code == "DTE":
                parsed_date = _parse_h_date(line)
                if parsed_date is not None:
                    track.flight_date = parsed_date
                else:
                    track.warnings.append(
                        IgcWarning("malformed_line", f"Invalid HFDTE record: {line!r}", line_no)
                    )
                    track.flags.add("malformed_line")
            if ":" in line[5:]:
                k, v = line[5:].split(":", 1)
                track.headers[f"{code}:{k.strip()}"] = v.strip()
            else:
                track.headers[code] = line[5:].strip()

        elif rec_type == "I":
            try:
                count = int(line[1:3])
                pos = 3
                for _ in range(count):
                    start_col = int(line[pos : pos + 2])
                    end_col = int(line[pos + 2 : pos + 4])
                    ext_code = line[pos + 4 : pos + 7]
                    if len(ext_code) != 3 or end_col < start_col:
                        raise ValueError("Invalid I extension specification")
                    track.extensions.append(IgcExtensionDef(start_col, end_col, ext_code))
                    pos += 7
            except Exception as exc:
                track.warnings.append(
                    IgcWarning("malformed_line", f"Malformed I record: {exc}", line_no)
                )
                track.flags.add("malformed_line")

        elif rec_type == "B":
            if len(line) < 35:
                track.warnings.append(
                    IgcWarning("malformed_line", f"Short B record ({len(line)} chars)", line_no)
                )
                track.flags.add("malformed_line")
                continue
            try:
                hh = int(line[1:3])
                mm = int(line[3:5])
                ss = int(line[5:7])
                utc_time = dt.time(hh, mm, ss)
                lat_deg = _parse_lat(line[7:15])
                lon_deg = _parse_lon(line[15:24])
                validity = line[24]
                if validity not in ("A", "V"):
                    raise ValueError(f"Invalid validity flag: {validity!r}")
                p_alt = _parse_alt(line[25:30])
                g_alt = _parse_alt(line[30:35])
            except Exception as exc:
                track.warnings.append(
                    IgcWarning("malformed_line", f"Malformed B record: {exc}", line_no)
                )
                track.flags.add("malformed_line")
                continue

            raw_sec = hh * 3600 + mm * 60 + ss
            fix_flags: list[str] = []

            if prev_raw_sec is not None and raw_sec < prev_raw_sec - 43200:
                day_offset += 1
                track.midnight_rollovers += 1
                track.flags.add("utc_midnight_rollover")
                fix_flags.append("utc_midnight_rollover")

            time_s = float(day_offset * 86400 + raw_sec)
            prev_raw_sec = raw_sec

            if validity == "V":
                fix_flags.append("validity_v")
                track.flags.add("validity_v")

            if prev_fix is not None:
                dt_s = time_s - prev_fix.time_s
                if dt_s > max_gap_s:
                    fix_flags.append("time_gap")
                    track.flags.add("time_gap")
                if dt_s > 0.0:
                    dist_m = _haversine_m(prev_fix.lat_deg, prev_fix.lon_deg, lat_deg, lon_deg)
                    if dist_m / dt_s > max_ground_speed_ms:
                        fix_flags.append("position_jump")
                        track.flags.add("position_jump")

            ext_values: dict[str, str] = {}
            for ext in track.extensions:
                if len(line) >= ext.end_col:
                    ext_values[ext.code] = line[ext.start_col - 1 : ext.end_col]

            fix = IgcFix(
                line_no=line_no,
                time_s=time_s,
                utc_time=utc_time,
                day_offset=day_offset,
                lat_deg=lat_deg,
                lon_deg=lon_deg,
                validity=validity,
                pressure_alt_m=p_alt,
                gnss_alt_m=g_alt,
                extensions=ext_values,
                flags=tuple(fix_flags),
            )
            track.fixes.append(fix)
            prev_fix = fix

        elif rec_type == "G":
            payload = line[1:]
            track.security_records.append(payload)
            if (
                len(payload) < 8
                or not re.fullmatch(r"[A-Za-z0-9]+", payload)
                or "INVALID" in payload.upper()
                or "BAD" in payload.upper()
            ):
                track.warnings.append(
                    IgcWarning(
                        "security_warning", f"Suspicious G security record: {line!r}", line_no
                    )
                )
                track.flags.add("security_warning")

        elif rec_type in ("C", "D", "E", "F", "J", "K", "L"):
            # Standard IGC records we don't need to unpack in P0
            continue
        else:
            track.warnings.append(
                IgcWarning("malformed_line", f"Unknown record type {rec_type!r}", line_no)
            )
            track.flags.add("malformed_line")

    if not track.security_records:
        track.warnings.append(IgcWarning("security_warning", "No G security record present"))
        track.flags.add("security_warning")

    # Separate-channel availability checks (pressure and GNSS evaluated independently)
    if track.fixes:
        p_vals = [f.pressure_alt_m for f in track.fixes if f.pressure_alt_m is not None]
        g_vals = [f.gnss_alt_m for f in track.fixes if f.gnss_alt_m is not None]
        if not p_vals or all(v == 0 for v in p_vals):
            track.pressure_alt_available = False
            track.flags.add("pressure_alt_missing_or_zero")
            track.warnings.append(
                IgcWarning(
                    "pressure_alt_missing_or_zero",
                    "Pressure altitude channel is missing or all zero",
                )
            )
        else:
            track.pressure_alt_available = True

        if not g_vals or all(v == 0 for v in g_vals):
            track.gnss_alt_available = False
            track.flags.add("gnss_alt_missing_or_zero")
            track.warnings.append(
                IgcWarning(
                    "gnss_alt_missing_or_zero", "GNSS altitude channel is missing or all zero"
                )
            )
        else:
            track.gnss_alt_available = True

    return track


def parse_igc_file(
    path: Path | str,
    *,
    max_gap_s: float = 15.0,
    max_ground_speed_ms: float = 50.0,
) -> IgcTrack:
    """Read and parse an IGC file from disk."""
    p = Path(path)
    text = p.read_text(encoding="utf-8", errors="replace")
    return parse_igc_text(
        text,
        source_name=p.name,
        max_gap_s=max_gap_s,
        max_ground_speed_ms=max_ground_speed_ms,
    )


@dataclass(frozen=True)
class FlightGroup:
    """Group of IGC tracks belonging to the same physical flight (e.g. Syride + XCTrack)."""

    tracks: tuple[IgcTrack, ...]
    estimated_offsets_s: dict[str, float]  # offset relative to tracks[0]


def _estimate_overlap_and_offset(
    ref: IgcTrack,
    other: IgcTrack,
    max_time_offset_s: int = 60,
    max_median_dist_m: float = 150.0,
) -> tuple[bool, float]:
    """Check whether two tracks represent the same flight up to a small clock offset."""
    if ref.flight_date is not None and other.flight_date is not None:
        if ref.flight_date != other.flight_date:
            return False, 0.0

    ref_fixes = ref.valid_fixes()
    oth_fixes = other.valid_fixes()
    if len(ref_fixes) < 5 or len(oth_fixes) < 5:
        return False, 0.0

    frame = SiteFrame(origin_lat_deg=ref_fixes[0].lat_deg, origin_lon_deg=ref_fixes[0].lon_deg)
    ref_map: dict[int, tuple[float, float]] = {}
    for f in ref_fixes:
        x, y, _ = frame.wgs84_to_local(f.lat_deg, f.lon_deg, 0.0)
        ref_map[int(round(f.time_s))] = (x, y)

    oth_pts: list[tuple[int, float, float]] = []
    for f in oth_fixes:
        x, y, _ = frame.wgs84_to_local(f.lat_deg, f.lon_deg, 0.0)
        oth_pts.append((int(round(f.time_s)), x, y))

    best_offset = 0
    best_median = float("inf")

    for offset in range(-max_time_offset_s, max_time_offset_s + 1):
        dists: list[float] = []
        for t_s, ox, oy in oth_pts:
            match = ref_map.get(t_s - offset)
            if match is not None:
                dists.append(math.hypot(ox - match[0], oy - match[1]))
        if len(dists) >= min(5, len(ref_map) // 2):
            dists.sort()
            med = dists[len(dists) // 2]
            if med < best_median:
                best_median = med
                best_offset = offset

    return (best_median <= max_median_dist_m), float(best_offset)


def group_multi_device_flights(
    tracks: list[IgcTrack],
    *,
    max_time_offset_s: int = 60,
    max_median_dist_m: float = 150.0,
) -> list[FlightGroup]:
    """Group IGC tracks recorded by multiple devices during the same flight (§6.3)."""
    groups: list[tuple[list[IgcTrack], dict[str, float]]] = []
    for trk in tracks:
        placed = False
        for members, offsets in groups:
            matched, est_offset = _estimate_overlap_and_offset(
                members[0],
                trk,
                max_time_offset_s=max_time_offset_s,
                max_median_dist_m=max_median_dist_m,
            )
            if matched:
                members.append(trk)
                offsets[trk.source_name] = est_offset
                placed = True
                break
        if not placed:
            groups.append(([trk], {trk.source_name: 0.0}))

    return [FlightGroup(tracks=tuple(m), estimated_offsets_s=o) for m, o in groups]
