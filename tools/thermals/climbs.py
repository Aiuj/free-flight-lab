"""Climbs in thermals, and the wind they reveal, from one flight (P3T-B1).

A climb is a stretch where the ground track turns a full circle within 40 s and the pilot gains
height. The wind is the centre of the circle that the ground speed draws while the glider turns: it
does not depend on how the pilot follows the thermal. The drift of the circles is kept beside it.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from tools.igc.batch import Flight

CIRCLE_WINDOW_S = 40.0
MIN_CLIMB_S = 45.0
MIN_GAIN_M = 30.0
MIN_CLIMB_MS = 0.2
JOIN_GAP_S = 8.0  # A glide between two thermals must not join them
# Sink of a usual wing in a thermal turn (estimate, the wing is rarely known).
TURN_SINK_MS = 1.3


@dataclass(frozen=True)
class Climb:
    """One climb, with one sample per second."""

    flight: int
    pilot: int
    date: str
    utc_s: float  # At the middle of the climb
    t: np.ndarray
    x: np.ndarray
    y: np.ndarray
    z: np.ndarray
    air_climb_ms: np.ndarray  # Vertical speed of the air around the glider
    centre_x: np.ndarray  # Centre of the circle being flown
    centre_y: np.ndarray
    wind_e_ms: float
    wind_n_ms: float
    drift_e_ms: float
    drift_n_ms: float
    airspeed_ms: float
    radius_m: float
    turns: float

    @property
    def wind_speed_ms(self) -> float:
        return math.hypot(self.wind_e_ms, self.wind_n_ms)

    @property
    def wind_from_deg(self) -> float:
        return math.degrees(math.atan2(-self.wind_e_ms, -self.wind_n_ms)) % 360.0

    @property
    def mean_climb_ms(self) -> float:
        return float((self.z[-1] - self.z[0]) / (self.t[-1] - self.t[0]))


def _smooth(v: np.ndarray, width: int) -> np.ndarray:
    if width <= 1 or v.size < 3:
        return v
    half = width // 2
    padded = np.pad(v, half, mode="edge")
    return np.convolve(padded, np.ones(2 * half + 1) / (2 * half + 1), mode="valid")


def fit_velocity_circle(vx: np.ndarray, vy: np.ndarray) -> tuple[float, float, float]:
    """(wind east, wind north, airspeed) from ground speeds in a turn, by least squares."""
    a = np.column_stack([2.0 * vx, 2.0 * vy, np.ones_like(vx)])
    (cx, cy, c), *_ = np.linalg.lstsq(a, vx**2 + vy**2, rcond=None)
    return float(cx), float(cy), math.sqrt(max(0.0, float(c + cx * cx + cy * cy)))


def _turning_wind(vx: np.ndarray, vy: np.ndarray) -> tuple[float, float, float]:
    """Wind and airspeed. Undoes what 3 s smoothing takes from the speed in a tight turn.

    A pilot opens the turn towards the core, so the loss is not even around the circle. Left alone it
    looks like wind.
    """
    wx, wy, airspeed = fit_velocity_circle(vx, vy)
    for _ in range(4):
        ax, ay = vx - wx, vy - wy
        rate = np.gradient(_smooth(np.unwrap(np.arctan2(ay, ax)), 5))
        kept = np.sinc(rate / math.pi) * (1.0 + 2.0 * np.cos(rate)) / 3.0
        kept = np.clip(kept, 0.5, 1.0)
        wx, wy, airspeed = fit_velocity_circle(wx + ax / kept, wy + ay / kept)
    return wx, wy, airspeed


def detect_climbs(flight: Flight, turn_sink_ms: float = TURN_SINK_MS) -> list[Climb]:
    """Climbs of a flight in order of time. Gaps in the log split a climb."""
    climbs: list[Climb] = []
    gaps = np.flatnonzero(np.diff(flight.utc_s) > 10.0) + 1
    for part in np.split(np.arange(flight.utc_s.size), gaps):
        if part.size >= 30 and flight.utc_s[part[-1]] - flight.utc_s[part[0]] >= MIN_CLIMB_S:
            climbs += _climbs_of_part(flight, part, turn_sink_ms)
    return climbs


def _climbs_of_part(flight: Flight, part: np.ndarray, sink: float) -> list[Climb]:
    raw_t = flight.utc_s[part]
    t = np.arange(math.ceil(raw_t[0]), math.floor(raw_t[-1]) + 1.0)
    x, y, z = (np.interp(t, raw_t, v[part]) for v in (flight.x_m, flight.y_m, flight.z_m))
    sx, sy = _smooth(x, 3), _smooth(y, 3)
    vx, vy = np.gradient(sx), np.gradient(sy)
    heading = np.unwrap(np.arctan2(vy, vx))
    half = int(CIRCLE_WINDOW_S // 2)
    if t.size <= 2 * half:
        return []
    turning = np.zeros(t.size, dtype=bool)
    full = np.abs(heading[2 * half :] - heading[: -2 * half]) >= 2.0 * math.pi
    for i in np.flatnonzero(full):
        turning[i : i + 2 * half + 1] = True
    # The window also holds the straight flight before and after the circles.
    ahead = np.minimum(np.arange(t.size) + 6, t.size - 1)
    behind = np.maximum(np.arange(t.size) - 6, 0)
    rate = np.abs(heading[ahead] - heading[behind]) / (ahead - behind)
    turning &= rate >= 0.5 * 2.0 * math.pi / CIRCLE_WINDOW_S

    out: list[Climb] = []
    edges = np.flatnonzero(np.diff(np.concatenate([[False], turning, [False]]).astype(int)))
    spans = [[int(a), int(b)] for a, b in zip(edges[::2], edges[1::2], strict=True)]
    joined: list[list[int]] = []
    for span in spans:
        if joined and span[0] - joined[-1][1] <= JOIN_GAP_S:
            joined[-1][1] = span[1]
        else:
            joined.append(span)
    zs = _smooth(z, 9)
    vz = np.gradient(zs)
    for a, b in joined:
        # Turning down to land is no climb: keep what lies between the lowest and highest point.
        a = a + int(np.argmin(zs[a:b]))
        b = a + int(np.argmax(zs[a:b])) + 1
        if b - a < MIN_CLIMB_S or zs[b - 1] - zs[a] < MIN_GAIN_M:
            continue
        if (zs[b - 1] - zs[a]) / (b - a) < MIN_CLIMB_MS:
            continue
        s = slice(a, b)
        turned = heading[b - 1] - heading[a]
        if abs(turned) < 2.0 * math.pi:
            continue
        wind_e, wind_n, airspeed = _turning_wind(vx[s], vy[s])
        rate = abs(turned) / (b - 1 - a)
        circle_s = max(8, round(2.0 * math.pi / rate))
        radius = airspeed / rate
        # Seen from the moving air the glider is one radius away from the centre, on the inside.
        side = 1.0 if turned > 0.0 else -1.0
        ax, ay = vx[s] - wind_e, vy[s] - wind_n
        speed = np.maximum(1.0, np.hypot(ax, ay))
        cx = _smooth(x[s] - side * radius * ay / speed, circle_s)
        cy = _smooth(y[s] + side * radius * ax / speed, circle_s)
        if b - a > 2 * circle_s:
            tt = t[s] - t[s].mean()
            drift_e = float(np.dot(tt, cx) / np.dot(tt, tt))
            drift_n = float(np.dot(tt, cy) / np.dot(tt, tt))
        else:
            drift_e, drift_n = wind_e, wind_n
        out.append(
            Climb(
                flight=flight.flight,
                pilot=flight.pilot,
                date=flight.date.isoformat(),
                utc_s=float(t[(a + b) // 2]),
                t=t[s],
                x=x[s],
                y=y[s],
                z=zs[s],
                air_climb_ms=vz[s] + sink,
                centre_x=cx,
                centre_y=cy,
                wind_e_ms=wind_e,
                wind_n_ms=wind_n,
                drift_e_ms=drift_e,
                drift_n_ms=drift_n,
                airspeed_ms=airspeed,
                radius_m=radius,
                turns=abs(turned) / (2.0 * math.pi),
            )
        )
    return out
