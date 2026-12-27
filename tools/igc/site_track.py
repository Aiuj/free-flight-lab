"""Project parsed IGC tracks into the local site frame and compare with terrain (P0 E5)."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from tools.igc.parser import IgcTrack
from tools.site_pipeline.terrain import TerrainProvider


@dataclass(frozen=True)
class SiteTrack:
    """IGC track projected into the local site frame with explicit altitude correction."""

    source_name: str
    altitude_channel: str  # "pressure" or "gnss"
    altitude_offset_m: float
    altitude_correction_note: str
    time_s: np.ndarray
    x_m: np.ndarray
    y_m: np.ndarray
    raw_alt_m: np.ndarray
    corrected_alt_m: np.ndarray
    terrain_m: np.ndarray
    height_agl_m: np.ndarray
    in_bounds: np.ndarray


def project_track_to_site(
    track: IgcTrack,
    terrain: TerrainProvider,
    *,
    channel: str = "gnss",
    altitude_offset_m: float | None = None,
    anchor_landing_terrain: bool = False,
    anchor_launch_terrain: bool = False,
) -> SiteTrack:
    """Project valid fixes of an IGC track into the site frame.

    Altitude handling (§6.3):
    - Pressure and GNSS channels are never silently mixed; the caller selects one.
    - If `altitude_offset_m` is given, it is added directly.
    - Otherwise, if `anchor_landing_terrain` is True, the last valid fix is anchored
      to the terrain height beneath it (standard QNH/geoid correction).
    - Otherwise, if `anchor_launch_terrain` is True, the first valid fix is anchored
      to the terrain height beneath it.
    """
    if channel not in ("pressure", "gnss"):
        raise ValueError(
            f"Unsupported altitude channel: {channel!r} (expected 'pressure' or 'gnss')"
        )

    if channel == "pressure" and not track.pressure_alt_available:
        raise ValueError(
            "Requested 'pressure' channel, but pressure altitude is missing or all zero"
        )
    if channel == "gnss" and not track.gnss_alt_available:
        raise ValueError("Requested 'gnss' channel, but GNSS altitude is missing or all zero")

    fixes = track.valid_fixes()
    if not fixes:
        raise ValueError(f"Track {track.source_name!r} has no valid fixes to project")

    lats = np.array([f.lat_deg for f in fixes], dtype=np.float64)
    lons = np.array([f.lon_deg for f in fixes], dtype=np.float64)
    times = np.array([f.time_s for f in fixes], dtype=np.float64)
    times = times - times[0]

    raw_alts = np.array(
        [
            float(f.pressure_alt_m if channel == "pressure" else f.gnss_alt_m)  # type: ignore[arg-type]
            for f in fixes
        ],
        dtype=np.float64,
    )

    xs, ys, _ = terrain.frame.wgs84_to_local_array(lats, lons)
    terrain_h, in_bounds = terrain.sample_points(xs, ys)

    if altitude_offset_m is not None:
        offset = float(altitude_offset_m)
        note = f"explicit {channel} offset {offset:+.2f} m"
    elif anchor_landing_terrain:
        offset = float(terrain_h[-1] - raw_alts[-1])
        note = f"{channel} anchored to landing terrain ({offset:+.2f} m)"
    elif anchor_launch_terrain:
        offset = float(terrain_h[0] - raw_alts[0])
        note = f"{channel} anchored to launch terrain ({offset:+.2f} m)"
    else:
        offset = 0.0
        note = f"uncorrected {channel} altitude (0.00 m)"

    corrected = raw_alts + offset
    agl = corrected - terrain_h

    return SiteTrack(
        source_name=track.source_name,
        altitude_channel=channel,
        altitude_offset_m=offset,
        altitude_correction_note=note,
        time_s=times,
        x_m=xs,
        y_m=ys,
        raw_alt_m=raw_alts,
        corrected_alt_m=corrected,
        terrain_m=terrain_h,
        height_agl_m=agl,
        in_bounds=in_bounds,
    )
