"""Tests for tools.igc covering every §6.3 synthetic fixture case."""

from __future__ import annotations

import pytest

from tools.igc.fixtures_gen import DEFAULT_IGC_FIXTURES_DIR
from tools.igc.parser import group_multi_device_flights, parse_igc_file
from tools.igc.site_track import project_track_to_site
from tools.site_pipeline.synthetic_site import DEFAULT_SYNTHETIC_SITE_DIR
from tools.site_pipeline.terrain import TerrainProvider


def test_valid_descent_separate_altitude_channels() -> None:
    trk = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "valid_descent.igc")
    assert trk.manufacturer_id == "SYR"
    assert trk.logger_id == "001"
    assert trk.flight_date is not None
    assert len(trk.fixes) == 101
    assert trk.pressure_alt_available
    assert trk.gnss_alt_available
    assert trk.flags == set()
    assert len(trk.extensions) == 1 and trk.extensions[0].code == "FXA"
    assert trk.fixes[0].extensions["FXA"] == "012"
    # Pressure (-18 m) and GNSS (+50 m) must remain distinct channels (~68 m apart)
    diff = trk.fixes[0].gnss_alt_m - trk.fixes[0].pressure_alt_m  # type: ignore[operator]
    assert abs(diff - 68) <= 1


def test_valid_ridge_soaring() -> None:
    trk = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "valid_ridge_soaring.igc")
    assert len(trk.fixes) == 241
    assert trk.flags == set()
    gnss_vals = [f.gnss_alt_m for f in trk.fixes if f.gnss_alt_m is not None]
    assert max(gnss_vals) - gnss_vals[0] > 30


def test_anomalies_v_gap_jump() -> None:
    trk = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "anomalies_v_gap_jump.igc")
    assert "validity_v" in trk.flags
    assert "time_gap" in trk.flags
    assert "position_jump" in trk.flags
    v_fixes = [f for f in trk.fixes if f.validity == "V"]
    assert len(v_fixes) == 2
    jump_fixes = [f for f in trk.fixes if "position_jump" in f.flags]
    assert len(jump_fixes) >= 1


def test_utc_midnight_rollover() -> None:
    trk = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "utc_midnight.igc")
    assert "utc_midnight_rollover" in trk.flags
    assert trk.midnight_rollovers == 1
    times = [f.time_s for f in trk.fixes]
    assert all(times[i] < times[i + 1] for i in range(len(times) - 1))
    assert trk.fixes[0].day_offset == 0
    assert trk.fixes[-1].day_offset == 1


def test_missing_pressure_and_gnss_altitudes() -> None:
    terrain = TerrainProvider.from_site_dir(DEFAULT_SYNTHETIC_SITE_DIR)

    p_miss = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "missing_pressure_alt.igc")
    assert "pressure_alt_missing_or_zero" in p_miss.flags
    assert not p_miss.pressure_alt_available
    assert p_miss.gnss_alt_available
    with pytest.raises(ValueError, match="pressure"):
        project_track_to_site(p_miss, terrain, channel="pressure")
    # GNSS still projects cleanly
    st_gnss = project_track_to_site(p_miss, terrain, channel="gnss", anchor_landing_terrain=True)
    assert len(st_gnss.x_m) == len(p_miss.valid_fixes())

    g_miss = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "missing_gnss_alt.igc")
    assert "gnss_alt_missing_or_zero" in g_miss.flags
    assert not g_miss.gnss_alt_available
    assert g_miss.pressure_alt_available
    with pytest.raises(ValueError, match="gnss"):
        project_track_to_site(g_miss, terrain, channel="gnss")


def test_two_device_flight_grouping() -> None:
    trk_a = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "two_device_syride.igc")
    trk_b = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "two_device_xctrack.igc")
    trk_other = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "valid_descent.igc")

    groups = group_multi_device_flights([trk_a, trk_b, trk_other])
    assert len(groups) == 2
    paired = [g for g in groups if len(g.tracks) == 2]
    assert len(paired) == 1
    assert abs(paired[0].estimated_offsets_s["two_device_xctrack.igc"] - 7.0) <= 1.0


def test_malformed_and_bad_security_no_crash() -> None:
    trk = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "malformed_bad_security.igc")
    assert "malformed_line" in trk.flags
    assert "security_warning" in trk.flags
    assert len(trk.fixes) == 2


def test_project_track_to_site_altitude_correction() -> None:
    terrain = TerrainProvider.from_site_dir(DEFAULT_SYNTHETIC_SITE_DIR)
    trk = parse_igc_file(DEFAULT_IGC_FIXTURES_DIR / "valid_descent.igc")

    st_gnss = project_track_to_site(trk, terrain, channel="gnss", anchor_landing_terrain=True)
    assert bool(st_gnss.in_bounds.all())
    assert abs(float(st_gnss.height_agl_m[-1])) < 1e-6
    assert abs(float(st_gnss.height_agl_m[0])) < 1.5
    assert abs(st_gnss.altitude_offset_m + 50.0) < 1.5

    st_baro = project_track_to_site(trk, terrain, channel="pressure", anchor_landing_terrain=True)
    assert abs(st_baro.altitude_offset_m - 18.0) < 1.5
