"""Coordinate frame conversions matching P0 §5.1 conventions.

World frame:
    Local site Transverse Mercator projection centred on the site origin:
    +x east, +y north, +z up (orthometric height in NGF-IGN69 / EPSG:5720), metres.

Wind convention:
    Wind velocity is stored as the velocity of the air (direction it blows towards).
    A meteorological "from" direction of 0 deg (north) has a negative y component.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np
from pyproj import CRS, Transformer

# La Romanière (Barres Rouges) reference coordinates from design §5.1 & P0 §5.4
ROMANIERE_LAUNCH_LAT_DEG = 43.7021
ROMANIERE_LAUNCH_LON_DEG = 4.9854
ROMANIERE_LAUNCH_FFVL_ALT_M = 251.0
ROMANIERE_LAUNCH_SYRIDE_ALT_M = 260.0

ROMANIERE_LANDING_LAT_DEG = 43.6958
ROMANIERE_LANDING_LON_DEG = 4.9867
ROMANIERE_LANDING_FFVL_ALT_M = 109.0


@dataclass(frozen=True)
class SiteFrame:
    """Local Transverse Mercator site frame (x east, y north, z up NGF-IGN69)."""

    origin_lat_deg: float
    origin_lon_deg: float
    origin_height_m: float = 0.0

    @property
    def proj4(self) -> str:
        return (
            f"+proj=tmerc +lat_0={self.origin_lat_deg:.8f} "
            f"+lon_0={self.origin_lon_deg:.8f} "
            "+k=1 +x_0=0 +y_0=0 +ellps=GRS80 +units=m +no_defs"
        )

    @property
    def crs(self) -> CRS:
        return CRS.from_proj4(self.proj4)

    def _wgs84_to_site(self) -> Transformer:
        return Transformer.from_crs(CRS.from_epsg(4326), self.crs, always_xy=True)

    def _site_to_wgs84(self) -> Transformer:
        return Transformer.from_crs(self.crs, CRS.from_epsg(4326), always_xy=True)

    def _lambert93_to_site(self) -> Transformer:
        return Transformer.from_crs(CRS.from_epsg(2154), self.crs, always_xy=True)

    def _site_to_lambert93(self) -> Transformer:
        return Transformer.from_crs(self.crs, CRS.from_epsg(2154), always_xy=True)

    def wgs84_to_local(
        self, lat_deg: float, lon_deg: float, height_m: float = 0.0
    ) -> tuple[float, float, float]:
        """Convert WGS84 (lat, lon, orthometric height) to local site (x, y, z)."""
        x, y = self._wgs84_to_site().transform(lon_deg, lat_deg)
        return float(x), float(y), float(height_m - self.origin_height_m)

    def local_to_wgs84(
        self, x_m: float, y_m: float, z_m: float = 0.0
    ) -> tuple[float, float, float]:
        """Convert local site (x, y, z) to WGS84 (lat_deg, lon_deg, height_m)."""
        lon_deg, lat_deg = self._site_to_wgs84().transform(x_m, y_m)
        return float(lat_deg), float(lon_deg), float(z_m + self.origin_height_m)

    def local_to_wgs84_array(
        self, x_m: np.ndarray, y_m: np.ndarray
    ) -> tuple[np.ndarray, np.ndarray]:
        """Vectorized local site frame to WGS84 (lat_deg, lon_deg)."""
        lon_deg, lat_deg = self._site_to_wgs84().transform(x_m, y_m)
        return np.asarray(lat_deg), np.asarray(lon_deg)

    def wgs84_to_local_array(
        self,
        lat_deg: np.ndarray,
        lon_deg: np.ndarray,
        height_m: np.ndarray | None = None,
    ) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """Vectorized WGS84 to local site frame conversion."""
        x, y = self._wgs84_to_site().transform(lon_deg, lat_deg)
        x_arr = np.asarray(x, dtype=np.float64)
        y_arr = np.asarray(y, dtype=np.float64)
        if height_m is None:
            z_arr = np.zeros_like(x_arr)
        else:
            z_arr = np.asarray(height_m, dtype=np.float64) - self.origin_height_m
        return x_arr, y_arr, z_arr

    def lambert93_to_local(
        self, easting_m: float, northing_m: float, height_m: float = 0.0
    ) -> tuple[float, float, float]:
        """Convert Lambert-93 (EPSG:2154) + NGF-IGN69 height to local site (x, y, z)."""
        x, y = self._lambert93_to_site().transform(easting_m, northing_m)
        return float(x), float(y), float(height_m - self.origin_height_m)

    def local_to_lambert93(
        self, x_m: float, y_m: float, z_m: float = 0.0
    ) -> tuple[float, float, float]:
        """Convert local site (x, y, z) to Lambert-93 (EPSG:2154) + NGF-IGN69 height."""
        easting, northing = self._site_to_lambert93().transform(x_m, y_m)
        return float(easting), float(northing), float(z_m + self.origin_height_m)


def wind_from_to_velocity(from_deg: float, speed_ms: float) -> tuple[float, float, float]:
    """Convert meteorological wind ('from' azimuth deg clockwise from N, speed m/s)
    to air velocity vector (u_east, v_north, w_up) in m/s.

    A wind from the north (0 deg) blows towards south -> (0, -speed, 0).
    A wind from the south (180 deg) blows towards north -> (0, +speed, 0).
    A wind from the west (270 deg) blows towards east -> (+speed, 0, 0).
    """
    rad = math.radians(from_deg)
    u = -speed_ms * math.sin(rad)
    v = -speed_ms * math.cos(rad)
    return (u, v, 0.0)


def velocity_to_wind_from(u_ms: float, v_ms: float) -> tuple[float, float]:
    """Convert horizontal air velocity (u_east, v_north) to meteorological (from_deg, speed_ms)."""
    speed = math.hypot(u_ms, v_ms)
    if speed == 0.0:
        return (0.0, 0.0)
    from_deg = (math.degrees(math.atan2(-u_ms, -v_ms)) + 360.0) % 360.0
    return (from_deg, speed)


def romaniere_site_frame() -> SiteFrame:
    """Return the default La Romanière local site frame centred on FFVL launch 1875."""
    return SiteFrame(
        origin_lat_deg=ROMANIERE_LAUNCH_LAT_DEG,
        origin_lon_deg=ROMANIERE_LAUNCH_LON_DEG,
        origin_height_m=0.0,
    )
