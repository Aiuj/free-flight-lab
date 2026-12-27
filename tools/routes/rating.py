"""Rate a route: distance, climbs, glide, landing in reach and level (P3T-D1).

Usage, for a hand-written file:
    uv run python -m tools.routes.rating --site <id> sites/<id>/sports/paragliding/routes.json

The pilot is flown along the route on paper. Between climbs the glide must reach the next climb or
turnpoint, clear the ground, and keep the official landing in reach at every point.
"""

from __future__ import annotations

import argparse
import json
import math
from collections.abc import Sequence
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

from tools.site_pipeline.site_def import DEFAULT_SITE_ID, SITE_DEF_DIR, SITES_DIR, load_site
from tools.site_pipeline.terrain import TerrainProvider
from tools.thermals.grid import HeightGrid

LEVEL_NAMES = {1: "Decouverte", 2: "Local", 3: "Parcours", 4: "Cross"}

# A generic EN-B wing at trim (estimates), and how much of its glide a plan may count on.
TRIM_SPEED_MS = 9.0
TRIM_SINK_MS = 1.1
GLIDE_SHARE = 0.75

LAUNCH_GAIN_M = 60.0  # Slope lift at the launch before leaving
CLIMB_ENTRY_M = 40.0  # Height above the source needed to find its thermal
CLIMB_USED = 0.6  # Share of the thermal's depth a pilot can count on
GROUND_CLEARANCE_M = 50.0
ARRIVAL_M = 50.0
GOAL_ARRIVAL_M = 20.0
LANDING_MARGIN_M = 30.0  # Height left over the landing for the approach
SLOPE_LIFT_SHARE = 0.7  # How much of the simulated slope lift a plan counts on
SLOPE_LIFT_TOP_M = 60.0  # Nobody plans to climb higher than this above the crest
SAMPLE_M = 40.0


@dataclass(frozen=True)
class Wind:
    from_deg: float = 180.0
    speed_ms: float = 2.5

    def tail(self, dx: float, dy: float) -> float:
        """Wind component along a direction, positive when it pushes."""
        size = math.hypot(dx, dy)
        if size == 0.0:
            return 0.0
        a = math.radians(self.from_deg)
        return self.speed_ms * (-math.sin(a) * dx - math.cos(a) * dy) / size


@dataclass
class Rating:
    distance_m: float
    climbs: list[str] = field(default_factory=list)
    required_glide: float = 0.0
    headwind_share: float = 0.0
    lowest_clearance_m: float = 0.0
    landing_glide: float = 0.0  # Worst glide needed to reach the landing from the route
    level: int = 1
    problems: list[str] = field(default_factory=list)

    @property
    def reachable(self) -> bool:
        return not self.problems


def planned_glide(wind: Wind, dx: float, dy: float) -> float:
    return GLIDE_SHARE * max(1.0, TRIM_SPEED_MS + wind.tail(dx, dy)) / TRIM_SINK_MS


def slope_lift(heights: HeightGrid, wind: Wind, x, y, z) -> np.ndarray:
    """Updraft over a slope that faces the wind, as in the simulation (ADR-0011, estimate)."""
    a = math.radians(wind.from_deg)
    e, n = -math.sin(a), -math.cos(a)
    crest = heights.height(x + 20.0 * e, y + 20.0 * n)
    before = heights.height(x - 100.0 * e, y - 100.0 * n)
    slope = np.clip(2.5 * (crest - before) / 120.0, 0.0, 0.7)
    return wind.speed_ms * slope * np.exp(-np.maximum(0.0, z - crest) / 160.0)


def shortest_path(turnpoints: Sequence[dict]) -> np.ndarray:
    """Points on the cylinders that make the route shortest. The start is flown from its centre."""
    centres = np.array([[t["east_m"], t["north_m"]] for t in turnpoints], dtype=float)
    radii = np.array([t["radius_m"] for t in turnpoints], dtype=float)
    pts = centres.copy()
    for _ in range(60):
        for i in range(1, len(pts)):
            before = pts[i - 1]
            after = pts[i + 1] if i + 1 < len(pts) else before
            # Nearest point of the cylinder to the straight line between its neighbours.
            seg = after - before
            size = float(seg @ seg)
            f = 0.0 if size == 0.0 else float(np.clip((centres[i] - before) @ seg / size, 0.0, 1.0))
            line = before + f * seg
            off = line - centres[i]
            dist = float(np.hypot(*off))
            pts[i] = line if dist <= radii[i] else centres[i] + off * radii[i] / dist
    return pts


def level_for(distance_m: float, climbs: int, required_glide: float) -> int:
    """1 slope and return, 2 one or two thermals, 3 small circuit, 4 cross-country."""
    if climbs == 0 and distance_m < 3000.0:
        level = 1
    elif climbs <= 2 and distance_m < 5000.0:
        level = 2
    elif climbs <= 5 and distance_m < 15000.0:
        level = 3
    else:
        level = 4
    # Long glides leave no room for a mistake.
    return min(4, level + 1) if required_glide > 7.0 and level < 3 else level


class RouteChecker:
    def __init__(
        self,
        heights: HeightGrid,
        sources: Sequence[dict],
        landing: tuple[float, float],
        wind: Wind,
        others: Sequence[tuple[float, float]] = (),
        launch: tuple[float, float] = (0.0, 0.0),
    ) -> None:
        self.heights = heights
        self.sources = {s["id"]: s for s in sources}
        # A plan counts on the main thermals only: the others come and go.
        self.sure = {i: s for i, s in self.sources.items() if s["main"]}
        self.landing = landing
        # Any official field will do on the way: a long route passes several.
        self.landings = [landing, *others]
        self.launch = launch
        self.wind = wind

    def climb_top(self, source: dict) -> float:
        return source["ground_m"] + CLIMB_USED * (source["top_alt_m"] - source["ground_m"])

    def _leg(self, a, b, z: float, floor: float) -> tuple[float, float, float, str]:
        """Glide from a to b. Returns arrival altitude, clearance, landing glide and the problem."""
        dx, dy = b[0] - a[0], b[1] - a[1]
        dist = math.hypot(dx, dy)
        if dist < 1.0:
            return z, float("inf"), 0.0, "" if z >= floor else f"arrives {floor - z:.0f} m too low"
        pace = max(1.0, TRIM_SPEED_MS + self.wind.tail(dx, dy))
        steps = max(1, math.ceil(dist / SAMPLE_M))
        f = np.linspace(0.0, 1.0, steps + 1)
        x, y = a[0] + f * dx, a[1] + f * dy
        ground = self.heights.height(x, y)
        alt = np.empty(steps + 1)
        alt[0] = z
        for k in range(steps):
            lift = SLOPE_LIFT_SHARE * float(slope_lift(self.heights, self.wind, x[k], y[k], alt[k]))
            rate = lift - TRIM_SINK_MS / GLIDE_SHARE
            if rate > 0.0 and alt[k] > ground[k] + SLOPE_LIFT_TOP_M:
                rate = 0.0  # Enough height: the pilot moves on
            alt[k + 1] = alt[k] + rate * dist / steps / pace
        clear = alt - ground
        # The first metres leave the launch or the climb, where the slope is close.
        away = np.hypot(x - a[0], y - a[1]) > 120.0
        near_end = np.hypot(x - b[0], y - b[1]) < 120.0
        judged = clear[away & ~near_end]
        lowest = float(judged.min()) if judged.size else float("inf")
        lost = np.ones(steps + 1, dtype=bool)
        best = np.full(steps + 1, np.inf)
        for field_e, field_n in self.landings:
            lx, ly = field_e - x, field_n - y
            to_land = np.hypot(lx, ly)
            field_m = float(self.heights.height(field_e, field_n))
            needed = to_land / np.maximum(1.0, alt - field_m - LANDING_MARGIN_M)
            possible = np.array(
                [planned_glide(self.wind, p, q) for p, q in zip(lx, ly, strict=True)]
            )
            lost &= (needed > possible) & (to_land > 150.0)
            best = np.minimum(best, np.where(to_land < 150.0, 0.0, needed))
        worst = float(np.max(best))
        problem = ""
        if float(clear[1:].min()) < 5.0:
            problem = "flies into the ground"
        elif alt[-1] < floor:
            problem = f"arrives {floor - alt[-1]:.0f} m too low"
        elif lowest < GROUND_CLEARANCE_M:
            problem = f"passes {lowest:.0f} m above the ground"
        elif bool(np.any(lost)):
            problem = "loses the landing"
        return float(alt[-1]), lowest, worst, problem

    def rate(self, route: dict) -> Rating:
        """Fly the route with as few climbs as possible.

        A climb is possible where a main thermal rises beside the start or a turnpoint.
        """
        tps = route["turnpoints"]
        pts = shortest_path(tps)
        legs = np.diff(pts, axis=0)
        lengths = np.hypot(legs[:, 0], legs[:, 1])
        rating = Rating(distance_m=round(float(lengths.sum()), 0))
        against = [
            n for (dx, dy), n in zip(legs, lengths, strict=True) if self.wind.tail(dx, dy) < -1.0
        ]
        rating.headwind_share = round(float(sum(against) / max(1.0, lengths.sum())), 2)

        # Stops: turnpoints, each with the source next to it if there is one.
        stops: list[tuple[tuple[float, float], dict | None, str]] = []
        for i, tp in enumerate(tps):
            near = min(
                self.sure.values(),
                key=lambda s: math.hypot(s["east_m"] - tp["east_m"], s["north_m"] - tp["north_m"]),
                default=None,
            )
            limit = max(220.0, tp["radius_m"])
            if near is not None and (
                tp["kind"] == "goal"
                or math.hypot(near["east_m"] - tp["east_m"], near["north_m"] - tp["north_m"])
                > limit
            ):
                near = None
            stops.append(((float(pts[i][0]), float(pts[i][1])), near, tp["name"]))

        z = float(self.heights.height(*stops[0][0])) + LAUNCH_GAIN_M
        self._best = None
        self._search(stops, 0, z, [], 0.0, float("inf"), 0.0)
        if self._best is None:
            rating.problems.append(self._why or "not reachable")
            rating.level = level_for(rating.distance_m, len(route.get("climbs", [])), 0.0)
            return rating
        climbs, glide, lowest, landing_glide = self._best
        rating.climbs = climbs
        rating.required_glide = round(glide, 1)
        rating.lowest_clearance_m = round(lowest, 0) if math.isfinite(lowest) else 0.0
        rating.landing_glide = round(landing_glide, 1)
        rating.level = level_for(rating.distance_m, len(climbs), glide)
        return rating

    _why = ""

    def _search(self, stops, i, z, climbs, glide, lowest, landing_glide) -> None:
        """Try each stop with and without climbing. Few stops, so every choice is tried."""
        if i == 0:
            self._why = ""
        if self._best is not None and len(climbs) >= len(self._best[0]):
            return
        if i == len(stops) - 1:
            self._best = (climbs, glide, lowest, landing_glide)
            return
        here, source, _ = stops[i]
        options = [(z, climbs)]
        if source is not None and z >= source["ground_m"] + CLIMB_ENTRY_M:
            top = self.climb_top(source)
            if top > z + 50.0:
                options.append((top, [*climbs, source["id"]]))
        for start, used in options:
            there, onward, name = stops[i + 1]
            ground = float(self.heights.height(*there))
            floor = ground + (GOAL_ARRIVAL_M if i + 2 == len(stops) else ARRIVAL_M)
            arrival, low, land, problem = self._leg(here, there, start, floor)
            if problem:
                self._why = f"{name}: {problem}"
                continue
            dist = math.hypot(there[0] - here[0], there[1] - here[1])
            # Along a slope in the wind the height lost says more than the distance flown.
            needed = dist / max(1.0, start - floor)
            if arrival >= start - 1.0:
                needed = 0.0
            self._search(
                stops,
                i + 1,
                arrival,
                used,
                max(glide, needed),
                min(lowest, low),
                max(landing_glide, land),
            )


def apply_rating(route: dict, rating: Rating) -> dict:
    """The route with its rating filled in, ready for the simulation."""
    out = dict(route)
    out["level"] = rating.level
    out["distance_m"] = rating.distance_m
    out["required_glide"] = rating.required_glide
    out["climbs_needed"] = len(rating.climbs)
    out["climbs"] = rating.climbs
    out["headwind_share"] = rating.headwind_share
    out["landing_glide"] = rating.landing_glide
    out["reachable"] = rating.reachable
    if rating.problems:
        out["problems"] = rating.problems
    else:
        out.pop("problems", None)
    return out


def fill_ground(route: dict, heights: HeightGrid) -> dict:
    out = dict(route)
    out["turnpoints"] = [
        t | {"ground_m": round(float(heights.height(t["east_m"], t["north_m"])), 1)}
        for t in route["turnpoints"]
    ]
    return out


def site_wind_from(site_id: str, chosen: float | None) -> float:
    """The chosen wind direction, else the one that suits the launch of the site."""
    if chosen is not None:
        return chosen
    known = (SITE_DEF_DIR / f"{site_id}.json").exists()
    return load_site(site_id).wind_from_deg if known else 180.0


def load_checker(site_dir: Path, wind: Wind) -> RouteChecker:
    terrain = TerrainProvider.from_site_dir(site_dir)
    overlay = json.loads(
        (site_dir / terrain.manifest["sports"]["paragliding"]).read_text(encoding="utf-8")
    )
    fields = [
        terrain.frame.wgs84_to_local(float(p["lat_deg"]), float(p["lon_deg"]))[:2]
        for p in (overlay["landing"], *overlay.get("landings", []))
    ]
    thermals = site_dir / "thermal" / "thermals.json"
    sources = (
        json.loads(thermals.read_text(encoding="utf-8"))["sources"] if thermals.exists() else []
    )
    start = overlay["launch"]
    east, north, _ = terrain.frame.wgs84_to_local(float(start["lat_deg"]), float(start["lon_deg"]))
    return RouteChecker(
        HeightGrid.from_terrain(terrain, 20.0),
        sources,
        fields[0],
        wind,
        fields[1:],
        (round(east, 2) + 0.0, round(north, 2) + 0.0),
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Rate the routes of a file")
    parser.add_argument("file", type=Path)
    parser.add_argument("--site", default=DEFAULT_SITE_ID)
    parser.add_argument("--site-dir", type=Path)
    parser.add_argument("--wind-from", type=float, help="Default: the wind of the launch")
    parser.add_argument("--wind-speed", type=float, default=2.5)
    parser.add_argument("--write", action="store_true", help="Store the ratings in the file")
    args = parser.parse_args(argv)
    checker = load_checker(
        args.site_dir or SITES_DIR / args.site,
        Wind(site_wind_from(args.site, args.wind_from), args.wind_speed),
    )
    data = json.loads(args.file.read_text(encoding="utf-8"))
    rated = []
    for route in data["routes"]:
        route = fill_ground(route, checker.heights)
        rating = checker.rate(route)
        rated.append(apply_rating(route, rating))
        state = "reachable" if rating.reachable else "; ".join(rating.problems)
        print(
            f"{route['id']}: level {rating.level} ({LEVEL_NAMES[rating.level]}), "
            f"{rating.distance_m / 1000:.1f} km, {len(rating.climbs)} climbs, "
            f"glide {rating.required_glide}, {state}"
        )
    if args.write:
        data["routes"] = rated
        args.file.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8", newline="\n")
    return 0 if all(r["reachable"] for r in rated) else 1


if __name__ == "__main__":
    raise SystemExit(main())
