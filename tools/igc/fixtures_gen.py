"""Generator for synthetic IGC test fixtures in tests/fixtures/igc/ (§6.3).

All tracks are purely synthetic (zero private pilot data).
"""

from __future__ import annotations

import math
from pathlib import Path

from tools.site_pipeline.frames import (
    ROMANIERE_LANDING_LAT_DEG,
    ROMANIERE_LANDING_LON_DEG,
    ROMANIERE_LAUNCH_LAT_DEG,
    ROMANIERE_LAUNCH_LON_DEG,
    romaniere_site_frame,
)
from tools.site_pipeline.synthetic_site import DEFAULT_SYNTHETIC_SITE_DIR
from tools.site_pipeline.terrain import TerrainProvider

DEFAULT_IGC_FIXTURES_DIR = Path(__file__).resolve().parents[2] / "tests" / "fixtures" / "igc"


def _fmt_lat(lat_deg: float) -> str:
    hemi = "N" if lat_deg >= 0 else "S"
    val = abs(lat_deg)
    deg = int(val)
    minutes = (val - deg) * 60.0
    m_int = int(minutes)
    m_thou = int(round((minutes - m_int) * 1000.0))
    if m_thou == 1000:
        m_thou = 0
        m_int += 1
    if m_int == 60:
        m_int = 0
        deg += 1
    return f"{deg:02d}{m_int:02d}{m_thou:03d}{hemi}"


def _fmt_lon(lon_deg: float) -> str:
    hemi = "E" if lon_deg >= 0 else "W"
    val = abs(lon_deg)
    deg = int(val)
    minutes = (val - deg) * 60.0
    m_int = int(minutes)
    m_thou = int(round((minutes - m_int) * 1000.0))
    if m_thou == 1000:
        m_thou = 0
        m_int += 1
    if m_int == 60:
        m_int = 0
        deg += 1
    return f"{deg:03d}{m_int:02d}{m_thou:03d}{hemi}"


def _fmt_alt(alt_m: float) -> str:
    v = int(round(alt_m))
    if v < 0:
        return f"-{abs(v):04d}"
    return f"{v:05d}"


def _fmt_time(total_sec: int) -> str:
    s = total_sec % 86400
    hh = s // 3600
    mm = (s % 3600) // 60
    ss = s % 60
    return f"{hh:02d}{mm:02d}{ss:02d}"


def _make_b_record(
    total_sec: int,
    lat_deg: float,
    lon_deg: float,
    validity: str,
    pressure_alt_m: float,
    gnss_alt_m: float,
    fxa: int = 12,
) -> str:
    return (
        f"B{_fmt_time(total_sec)}{_fmt_lat(lat_deg)}{_fmt_lon(lon_deg)}"
        f"{validity}{_fmt_alt(pressure_alt_m)}{_fmt_alt(gnss_alt_m)}{fxa:03d}"
    )


def _header(mfg: str, lid: str, ddmmyy: str, device: str) -> list[str]:
    return [
        f"A{mfg}{lid}",
        f"HFDTE{ddmmyy}",
        "HFPLTPILOTINCHARGE:SYNTHETIC TEST PILOT",
        "HFGTYGLIDERTYPE:GENERIC-EN-B-P0",
        f"HFFTYFRTYPE:{device}",
        "I013638FXA",
    ]


def generate_all_igc_fixtures(
    out_dir: Path | str = DEFAULT_IGC_FIXTURES_DIR,
    site_dir: Path | str = DEFAULT_SYNTHETIC_SITE_DIR,
) -> Path:
    """Generate all §6.3 synthetic IGC fixture files."""
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    frame = romaniere_site_frame()
    terrain = TerrainProvider.from_site_dir(site_dir)

    lx, ly, _ = frame.wgs84_to_local(ROMANIERE_LAUNCH_LAT_DEG, ROMANIERE_LAUNCH_LON_DEG, 0.0)
    land_x, land_y, _ = frame.wgs84_to_local(
        ROMANIERE_LANDING_LAT_DEG, ROMANIERE_LANDING_LON_DEG, 0.0
    )
    z_launch = terrain.height(lx, ly)
    z_land = terrain.height(land_x, land_y)

    # 1. valid_descent.igc: smooth 100 s glide from launch 1875 to landing 1876
    # Pressure alt has -18 m QNH offset; GNSS alt has +50 m geoid-ellipsoid offset (Provence)
    lines = _header("SYR", "001", "150526", "SYRIDE SYNTHETIC")
    t0 = 12 * 3600
    for i in range(101):
        frac = i / 100.0
        x = lx + frac * (land_x - lx) + 25.0 * math.sin(math.pi * frac)
        y = ly + frac * (land_y - ly)
        # Smooth glide staying above terrain until landing
        z_true = z_launch + frac * (z_land - z_launch) + 12.0 * math.sin(math.pi * frac)
        lat, lon, _ = frame.local_to_wgs84(x, y, z_true)
        lines.append(_make_b_record(t0 + i, lat, lon, "A", z_true - 18.0, z_true + 50.0))
    lines.append("G9F4A2C8E1B7D6035A1C4E9F2B8D0371")
    (out / "valid_descent.igc").write_text("\n".join(lines) + "\n", encoding="utf-8")

    # 2. valid_ridge_soaring.igc: 240 s ridge soaring along south slope then glide to landing
    lines = _header("XCT", "002", "150526", "XCTRACK SYNTHETIC")
    t0 = 14 * 3600
    for i in range(241):
        if i <= 160:
            # Two figure-8 soaring beats along the south-facing ridge (y around -90 m)
            phase = i / 160.0 * 2.0 * math.pi
            x = 260.0 * math.sin(phase)
            y = -85.0 + 35.0 * math.cos(2.0 * phase)
            z_true = z_launch + 35.0 * math.sin(0.5 * phase) + 15.0 * math.sin(phase)
        else:
            frac = (i - 160) / 80.0
            x0_end = 0.0
            y0_end = -50.0
            z0_end = z_launch
            x = x0_end + frac * (land_x - x0_end)
            y = y0_end + frac * (land_y - y0_end)
            z_true = z0_end + frac * (z_land - z0_end)
        lat, lon, _ = frame.local_to_wgs84(x, y, z_true)
        lines.append(_make_b_record(t0 + i, lat, lon, "A", z_true - 12.0, z_true + 49.0))
    lines.append("G8E3B1D7F0A5C9246E2B3D8F1A9C0462")
    (out / "valid_ridge_soaring.igc").write_text("\n".join(lines) + "\n", encoding="utf-8")

    # 3. anomalies_v_gap_jump.igc: V flags, 35 s gap, and 2 km position jump
    lines = _header("SYR", "003", "150526", "SYRIDE SYNTHETIC")
    t = 13 * 3600
    for i in range(40):
        if i == 15:
            t += 35  # 35 s gap
        else:
            t += 1
        frac = i / 40.0
        x = lx + frac * (land_x - lx)
        y = ly + frac * (land_y - ly)
        z_true = z_launch + frac * (z_land - z_launch)
        validity = "V" if i in (5, 6) else "A"
        if i == 25:
            x += 2200.0  # 2.2 km jump in 1 s
        lat, lon, _ = frame.local_to_wgs84(x, y, z_true)
        lines.append(_make_b_record(t, lat, lon, validity, z_true, z_true + 50.0))
    lines.append("G7D2C0E6A9B4F8135D1C2E7A0B8F9351")
    (out / "anomalies_v_gap_jump.igc").write_text("\n".join(lines) + "\n", encoding="utf-8")

    # 4. utc_midnight.igc: crosses 23:59:59 -> 00:00:00 UTC
    lines = _header("XCT", "004", "150526", "XCTRACK SYNTHETIC")
    t_start = 23 * 3600 + 59 * 60 + 30
    for i in range(60):
        frac = i / 60.0
        x = lx + frac * 300.0
        y = ly - frac * 300.0
        z_true = z_launch - frac * 60.0
        lat, lon, _ = frame.local_to_wgs84(x, y, z_true)
        lines.append(_make_b_record(t_start + i, lat, lon, "A", z_true, z_true + 50.0))
    lines.append("G6C1B9D5F8A3E7024C0B1D6F9A7E8240")
    (out / "utc_midnight.igc").write_text("\n".join(lines) + "\n", encoding="utf-8")

    # 5a. missing_pressure_alt.igc (pressure alt all zero, GNSS valid)
    lines = _header("XCT", "005", "150526", "XCTRACK NO-BARO")
    t0 = 15 * 3600
    for i in range(30):
        frac = i / 29.0
        x = lx + frac * (land_x - lx)
        y = ly + frac * (land_y - ly)
        z_true = z_launch + frac * (z_land - z_launch)
        lat, lon, _ = frame.local_to_wgs84(x, y, z_true)
        lines.append(_make_b_record(t0 + i, lat, lon, "A", 0.0, z_true + 50.0))
    lines.append("G5B0A8C4E7F2D6913B9A0C5E8F6D7139")
    (out / "missing_pressure_alt.igc").write_text("\n".join(lines) + "\n", encoding="utf-8")

    # 5b. missing_gnss_alt.igc (GNSS alt all zero, pressure valid)
    lines = _header("SYR", "006", "150526", "SYRIDE BARO-ONLY")
    t0 = 15 * 3600 + 600
    for i in range(30):
        frac = i / 29.0
        x = lx + frac * (land_x - lx)
        y = ly + frac * (land_y - ly)
        z_true = z_launch + frac * (z_land - z_launch)
        lat, lon, _ = frame.local_to_wgs84(x, y, z_true)
        lines.append(_make_b_record(t0 + i, lat, lon, "A", z_true - 10.0, 0.0))
    lines.append("G4A9F7B3D6E1C5802A8F9B4D7E5C6028")
    (out / "missing_gnss_alt.igc").write_text("\n".join(lines) + "\n", encoding="utf-8")

    # 6. Two-device recording of the same flight with +7 s clock offset
    lines_a = _header("SYR", "010", "160526", "SYRIDE SYS-NAV")
    lines_b = _header("XCT", "020", "160526", "XCTRACK PHONE")
    t0 = 11 * 3600
    for i in range(60):
        frac = i / 59.0
        x = lx + frac * (land_x - lx) + 15.0 * math.sin(2.0 * math.pi * frac)
        y = ly + frac * (land_y - ly)
        z_true = z_launch + frac * (z_land - z_launch)
        lat_a, lon_a, _ = frame.local_to_wgs84(x, y, z_true)
        # Device B has +7 s clock offset and ~2 m horizontal GPS offset
        lat_b, lon_b, _ = frame.local_to_wgs84(x + 2.0, y - 1.5, z_true)
        lines_a.append(_make_b_record(t0 + i, lat_a, lon_a, "A", z_true - 15.0, z_true + 48.0))
        lines_b.append(_make_b_record(t0 + i + 7, lat_b, lon_b, "A", z_true - 14.0, z_true + 52.0))
    lines_a.append("G3F8E6A2C5D0B4791F7E8A3C6D4B5917")
    lines_b.append("G2E7D5F1B4C9A3680E6D7F2B5C3A4806")
    (out / "two_device_syride.igc").write_text("\n".join(lines_a) + "\n", encoding="utf-8")
    (out / "two_device_xctrack.igc").write_text("\n".join(lines_b) + "\n", encoding="utf-8")

    # 7. malformed_bad_security.igc: malformed B lines, unknown line, invalid G security record
    lines = _header("SYR", "099", "150526", "SYRIDE CORRUPT-TEST")
    lines.append("B1200004342126N00459124EA0025000300012")
    lines.append("B_THIS_IS_MALFORMED_SHORT")
    lines.append("ZUNKNOWN_RECORD_LINE")
    lines.append("B1200014342120N00459125EA0024900299012")
    lines.append("G_INVALID_SECURITY_SIGNATURE!!!")
    (out / "malformed_bad_security.igc").write_text("\n".join(lines) + "\n", encoding="utf-8")

    return out


if __name__ == "__main__":
    p = generate_all_igc_fixtures()
    print(f"Generated synthetic IGC fixtures in {p}")
