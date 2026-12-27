"""Synthetic thermal flights with a known answer, to prove the analysis (no real pilot data)."""

from __future__ import annotations

import datetime as dt
import math
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from tools.igc.fixtures_gen import _header, _make_b_record
from tools.site_pipeline.frames import SiteFrame
from tools.thermals.grid import HeightGrid

AIRSPEED_MS = 9.5
SINK_MS = 1.2


@dataclass(frozen=True)
class TrueThermal:
    x_m: float
    y_m: float
    radius_m: float
    core_ms: float
    top_m: float


@dataclass(frozen=True)
class SyntheticDay:
    date: dt.date
    from_deg: float
    speed_ms: float
    hour_utc: float

    @property
    def wind(self) -> tuple[float, float]:
        a = math.radians(self.from_deg)
        return -self.speed_ms * math.sin(a), -self.speed_ms * math.cos(a)


def column(th: TrueThermal, day: SyntheticDay, ground_m: float, z: float):
    """Centre, radius and core speed at one altitude: the column of the simulation (ADR-0017)."""
    h = max(0.0, z - ground_m)
    lean = min(0.85, 0.6 * day.speed_ms / max(1.1, th.core_ms))
    we, wn = day.wind
    unit = max(1e-9, day.speed_ms)
    cx = th.x_m + lean * h * we / unit
    cy = th.y_m + lean * h * wn / unit

    def ramp(lo: float, hi: float, v: float) -> float:
        f = min(1.0, max(0.0, (v - lo) / (hi - lo)))
        return f * f * (3.0 - 2.0 * f)

    depth = th.top_m - ground_m
    core = th.core_ms * (0.55 + 0.45 * ramp(0.0, 120.0, h)) * (1.0 - ramp(0.75 * depth, depth, h))
    return cx, cy, th.radius_m * (0.55 + 1.1 * h / (h + 500.0)), core


def fly(
    day: SyntheticDay,
    thermals: Sequence[TrueThermal],
    order: Sequence[int],
    heights: HeightGrid,
    rng: np.random.Generator,
    *,
    start=(0.0, 0.0),
    start_height_m: float = 160.0,
    landing=(104.8, -700.0),
    offset_s: float = 0.0,
):
    """Fly from thermal to thermal, circle up in each, then land. Returns t, x, y, z at 1 Hz."""
    dt_s = 0.5
    we, wn = day.wind
    x, y = start
    z = float(heights.height(x, y)) + start_height_m  # The ridge gave some height already
    heading = math.pi * 1.5
    t = day.hour_utc * 3600.0 + offset_s
    rows = [(t, x, y, z)]
    grounds = [float(heights.height(th.x_m, th.y_m)) for th in thermals]
    plan = list(order)
    side = 1.0
    circling = False
    step = 0
    radius = 26.0
    leave_at = 0.0
    while step < 4 * 3600:
        ground = float(heights.height(x, y))
        if z <= ground:
            break
        turn = 0.0
        if plan:
            th, g = thermals[plan[0]], grounds[plan[0]]
            cx, cy, _, _ = column(th, day, g, z)
            to_x, to_y = cx - x, cy - y
            if not circling and math.hypot(to_x, to_y) < 45.0:
                circling = True
                side = float(rng.choice([-1.0, 1.0]))
                radius = float(rng.uniform(22.0, 34.0))
                leave_at = g + float(rng.uniform(0.6, 0.85)) * (th.top_m - g)
            if circling:
                # Circle, and open the turn when flying towards the core.
                ex = cx - (x - side * radius * math.sin(heading))
                ey = cy - (y + side * radius * math.cos(heading))
                away = math.hypot(ex, ey)
                along = math.cos(heading - math.atan2(ey, ex)) if away > 1.0 else 0.0
                turn = side * AIRSPEED_MS / radius * (1.0 - 0.75 * math.tanh(away / 30.0) * along)
                if z > leave_at or step > 3 * 3600:
                    plan.pop(0)
                    circling = False
            elif z < ground + 15.0:
                plan.clear()
        else:
            to_x, to_y = landing[0] - x, landing[1] - y
        if not circling:
            # Point the nose so that the track leads to the target.
            course = math.atan2(to_y, to_x)
            cross = -we * math.sin(course) + wn * math.cos(course)
            aim = course - math.asin(max(-0.9, min(0.9, cross / AIRSPEED_MS)))
            error = (aim - heading + math.pi) % (2.0 * math.pi) - math.pi
            turn = max(-0.35, min(0.35, error))
            if not plan and math.hypot(to_x, to_y) < 60.0 and z > ground + 30.0:
                turn = 0.35
        heading += turn * dt_s
        lift = 0.0
        for th, g in zip(thermals, grounds, strict=True):
            cx, cy, r, core = column(th, day, g, z)
            lift += core * math.exp(-((x - cx) ** 2 + (y - cy) ** 2) / r**2)
        x += (AIRSPEED_MS * math.cos(heading) + we) * dt_s
        y += (AIRSPEED_MS * math.sin(heading) + wn) * dt_s
        z += (lift - SINK_MS) * dt_s
        step += 1
        if step % 2 == 0:
            rows.append((t + step * dt_s, x, y, z))
    end = rows[-1]
    ground = float(heights.height(end[1], end[2]))
    rows += [(end[0] + k, end[1], end[2], ground) for k in range(1, 25)]
    return np.array(rows).T


def write_igc(
    path: Path,
    frame: SiteFrame,
    date: dt.date,
    track: np.ndarray,
    rng: np.random.Generator,
    pilot: str,
) -> None:
    """Write the flight as IGC with receiver noise and an altitude offset, as a real file has."""
    lines = _header("XSY", "001", date.strftime("%d%m%y"), "SYNTHETIC")
    lines[2] = f"HFPLTPILOTINCHARGE:{pilot}"
    n = track.shape[1]
    # GNSS error wanders slowly: white noise at 1 Hz would be unrealistic.
    wander = np.cumsum(rng.normal(0.0, 0.15, (2, n)), axis=1)
    wander -= np.linspace(0.0, 1.0, n) * wander[:, -1:]
    lat, lon = frame.local_to_wgs84_array(track[1] + wander[0], track[2] + wander[1])
    for t, la, lo, z in zip(track[0], lat, lon, track[3], strict=True):
        lines.append(_make_b_record(int(t), la, lo, "A", z - 22.0, z + 50.0))
    lines.append("G0123456789ABCDEF")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
