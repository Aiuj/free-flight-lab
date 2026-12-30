"""Propose routes for a site from its thermals and, if there are any, its flights (P3T-D2).

Usage:
    uv run python -m tools.routes.propose --site romaniere-barres-rouges

Writes `sites/<id>/sports/paragliding/routes.json`. Every proposed route passes the reachability
check of `tools.routes.rating`: each leg is in glide of the climb before it, with the official
landing in reach. Levels 1 to 3 are searched for. Circuits that pilots describe, such as a lake
tour, come from the `routes` of the site definition and are kept only when they pass the check.
"""

from __future__ import annotations

import argparse
import itertools
import json
import math
from collections import defaultdict
from collections.abc import Sequence
from pathlib import Path

from tools.igc.batch import Flight, import_folder, private_root
from tools.routes.rating import (
    Rating,
    RouteChecker,
    Wind,
    apply_rating,
    fill_ground,
    load_checker,
    site_wind_from,
)
from tools.site_pipeline.site_def import (
    DEFAULT_SITE_ID,
    SITE_DEF_DIR,
    SITES_DIR,
    SiteDefinition,
    load_site,
)
from tools.site_pipeline.terrain import TerrainProvider
from tools.thermals.climbs import detect_climbs
from tools.thermals.model import MIN_FLIGHTS, MIN_PILOTS

START_RADIUS_M = 60.0
TURN_RADIUS_M = 150.0
GOAL_RADIUS_M = 120.0
SEARCH_COUNT = 20  # Sources nearest to the launch that levels 1 to 3 may use
TARGET_M = {1: 1500.0, 2: 3000.0, 3: 6000.0}
NAMES = {1: "La pente et retour", 2: "Le thermique du coin", 3: "Le petit triangle"}
TEXTS = {
    1: "Longer la pente puis se poser. Aucun thermique necessaire.",
    2: "Monter dans un thermique, virer sur la crete, revenir se poser.",
    3: "Une boucle avec plusieurs montees, toujours a portee de l'atterrissage.",
}


def _turnpoint(name: str, kind: str, east: float, north: float, radius: float) -> dict:
    return {
        "name": name,
        "kind": kind,
        "east_m": round(east, 1),
        "north_m": round(north, 1),
        "radius_m": radius,
    }


def _route(
    route_id: str, level: int, middle: Sequence[dict], launch, landing, provenance: dict
) -> dict:
    return {
        "id": route_id,
        "name": NAMES.get(level, ""),
        "description": TEXTS.get(level, ""),
        "status": "estimate",
        "turnpoints": [
            _turnpoint("Decollage", "start", launch[0], launch[1], START_RADIUS_M),
            *middle,
            _turnpoint("Atterrissage", "goal", landing[0], landing[1], GOAL_RADIUS_M),
        ],
        "provenance": provenance,
    }


def slope_points(checker: RouteChecker) -> list[tuple[float, float]]:
    """Places along the launch slope at about the launch height, in the wind."""
    a = math.radians(checker.wind.from_deg)
    ue, un = round(math.sin(a), 12) + 0.0, round(math.cos(a), 12) + 0.0  # Towards the wind
    e0, n0 = checker.launch
    launch = float(checker.heights.height(e0, n0))
    out = []
    for along in range(-600, 601, 40):
        if abs(along) < 160:
            continue
        for back in range(-300, 301, 20):
            east, north = e0 - un * along - ue * back, n0 + ue * along - un * back
            ground = float(checker.heights.height(east, north))
            before = float(checker.heights.height(east + 100.0 * ue, north + 100.0 * un))
            if abs(ground - (launch - 40.0)) < 10.0 and ground - before > 15.0:
                out.append((east, north))
                break
    return out


def _score(level: int, rating: Rating, roundness: float) -> float:
    """Lower is better: near the target length, easy glides, few climbs, and a loop, not a line."""
    length = abs(rating.distance_m - TARGET_M[level]) / TARGET_M[level]
    return length + 0.08 * rating.required_glide + 0.05 * len(rating.climbs) - 6.0 * roundness


def _roundness(route: dict) -> float:
    """Area over squared length: 0 for a line flown twice, 0.05 for an equilateral triangle."""
    pts = [(t["east_m"], t["north_m"]) for t in route["turnpoints"]]
    ring = list(zip(pts, [*pts[1:], pts[0]], strict=True))
    area = abs(sum(a[0] * b[1] - b[0] * a[1] for a, b in ring)) / 2.0
    length = sum(math.dist(a, b) for a, b in ring)
    return area / max(1.0, length * length)


def propose_from_terrain(checker: RouteChecker) -> list[dict]:
    """One route per level from 1 to 3, the best that passes the check."""
    provenance = {
        "generator": "tools.routes.propose",
        "basis": "terrain",
        "flights": 0,
        "pilots": 0,
    }
    best: dict[int, tuple[float, dict]] = {}

    def consider(level: int, middle: list[dict], landing=checker.landing) -> None:
        route = fill_ground(
            _route(f"level-{level}", level, middle, checker.launch, landing, provenance),
            checker.heights,
        )
        rating = checker.rate(route)
        if not rating.reachable or rating.level != level:
            return
        score = _score(level, rating, _roundness(route) if level > 1 else 0.0)
        if level not in best or score < best[level][0]:
            best[level] = (score, apply_rating(route, rating))

    e0, n0 = checker.launch

    def away(s: dict) -> float:
        return math.hypot(s["east_m"] - e0, s["north_m"] - n0)

    slope = slope_points(checker)
    # A high launch may only reach a nearer field than the main one without a climb.
    for landing in checker.landings:
        if 1 in best:
            break
        for east, north in slope:
            if abs(north - n0) > abs(east - e0):
                side = "nord" if north > n0 else "sud"
            else:
                side = "ouest" if east < e0 else "est"
            middle = [_turnpoint(f"Pente {side}", "turnpoint", east, north, 100.0)]
            consider(1, middle, landing)

    # Stable order: the file order decides between equal scores.
    near_first = sorted(checker.sources.values(), key=away)
    allowed = {s["id"] for s in near_first[:SEARCH_COUNT]}
    sources = [s for s in checker.sources.values() if s["id"] in allowed]
    main = [s for s in sources if s["main"]]
    near = [s for s in main if away(s) > 150.0]

    def balise(k: int, s: dict) -> dict:
        return _turnpoint(f"Balise {k}", "turnpoint", s["east_m"], s["north_m"], TURN_RADIUS_M)

    for a in near:
        consider(2, [balise(1, a)])
        for b in near:
            if a is not b:
                consider(2, [balise(1, a), balise(2, b)])
    far = [s for s in sources if away(s) > 150.0]
    for count in (2, 3):
        for combo in itertools.permutations(far, count):
            consider(3, [balise(k + 1, s) for k, s in enumerate(combo)])
    return [best[level][1] for level in sorted(best)]


def curated_routes(site: SiteDefinition, checker: RouteChecker) -> list[dict]:
    """Circuits of the site definition, rated. One that fails the check is reported and dropped."""
    fields = {p.get("short_name", p["name"]): p for p in (site.landing, *site.landings)}
    # Cross-country pilots accept an outlanding, so a circuit may count on the open fields too.
    checker = RouteChecker(
        checker.heights,
        list(checker.sources.values()),
        checker.landing,
        checker.wind,
        [*checker.landings[1:], *((f["east_m"], f["north_m"]) for f in site.open_fields)],
        checker.launch,
    )
    out = []
    for spec in site.routes:
        middle = []
        for t in spec["turnpoints"]:
            at = checker.sources[t["thermal"]] if "thermal" in t else t
            middle.append(
                _turnpoint(
                    t["name"],
                    "turnpoint",
                    at["east_m"],
                    at["north_m"],
                    t.get("radius_m", TURN_RADIUS_M),
                )
            )
        goal = fields[spec["landing"]]
        landing = site.frame.wgs84_to_local(float(goal["lat_deg"]), float(goal["lon_deg"]))
        provenance = {
            "generator": "tools.routes.propose",
            "basis": spec.get("basis", "published descriptions"),
        }
        provenance |= {"flights": 0, "pilots": 0}
        route = _route(spec["id"], 4, middle, checker.launch, landing, provenance)
        route |= {"name": spec["name"], "description": spec["description"]}
        route = fill_ground(route, checker.heights)
        rating = checker.rate(route)
        if rating.reachable:
            out.append(apply_rating(route, rating))
        else:
            print(f"{spec['id']} is not reachable: {'; '.join(rating.problems)}")
    return out


def propose_from_flights(
    checker: RouteChecker, flights: Sequence[Flight], *, max_distance_m: float = 220.0
) -> list[dict]:
    """Orders of climbs shared by enough flights and pilots, as routes."""
    from tools.thermals.model import rebuild_columns

    patterns: dict[tuple[str, ...], set[tuple[int, int]]] = defaultdict(set)
    climbs = [(f, detect_climbs(f)) for f in flights]
    columns = rebuild_columns([c for _, found in climbs for c in found], checker.heights)
    by_flight: dict[int, list] = defaultdict(list)
    for c in columns:
        by_flight[c.climb.flight].append(c)
    pilots = {f.flight: f.pilot for f in flights}
    for number, found in by_flight.items():
        order: list[str] = []
        for c in sorted(found, key=lambda k: k.climb.utc_s):
            gaps = {
                s["id"]: math.hypot(s["east_m"] - c.trigger_x, s["north_m"] - c.trigger_y)
                for s in checker.sources.values()
            }
            if not gaps:
                continue
            nearest = min(gaps, key=lambda k: (gaps[k], k))
            if gaps[nearest] <= max_distance_m and (not order or order[-1] != nearest):
                order.append(nearest)
        if order:
            patterns[tuple(order)].add((number, pilots[number]))

    out = []
    ranked = sorted(patterns.items(), key=lambda p: (-len(p[1]), p[0]))
    for order, who in ranked:
        people = len({pilot for _, pilot in who})
        if len(who) < MIN_FLIGHTS or people < MIN_PILOTS:
            continue
        middle = [
            _turnpoint(
                f"Balise {k + 1}",
                "turnpoint",
                checker.sources[i]["east_m"],
                checker.sources[i]["north_m"],
                TURN_RADIUS_M,
            )
            for k, i in enumerate(order)
        ]
        provenance = {
            "generator": "tools.routes.propose",
            "basis": "flights",
            "flights": len(who),
            "pilots": people,
        }
        route = fill_ground(
            _route(f"flown-{len(out) + 1}", 2, middle, checker.launch, checker.landing, provenance),
            checker.heights,
        )
        rating = checker.rate(route)
        if rating.reachable:
            route = apply_rating(route, rating)
            route["name"] = f"Vol classique {len(out) + 1}"
            route["description"] = "Montees que plusieurs pilotes enchainent sur ce site."
            out.append(route)
    return out


def routes_document(site_id: str, routes: Sequence[dict], wind: Wind) -> dict:
    return {
        "schema_version": 0,
        "site_id": site_id,
        "status": "estimate",
        "note": "Training routes for the simulator. Airspace is not checked. Not advice for real flying.",
        "rated_for_wind": {"from_deg": wind.from_deg, "speed_ms": wind.speed_ms},
        "routes": list(routes),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Propose the routes of a site")
    parser.add_argument("--site", default=DEFAULT_SITE_ID)
    parser.add_argument("--tracks", type=Path)
    parser.add_argument("--wind-from", type=float, help="Default: the wind of the launch")
    parser.add_argument("--wind-speed", type=float, default=2.5)
    args = parser.parse_args(argv)
    site_dir = SITES_DIR / args.site
    wind = Wind(site_wind_from(args.site, args.wind_from), args.wind_speed)
    checker = load_checker(site_dir, wind)
    routes = []
    folder = args.tracks or private_root() / "tracks" / args.site
    if folder.is_dir():
        flights = import_folder(folder, TerrainProvider.from_site_dir(site_dir)).flights
        routes += propose_from_flights(checker, flights)
    routes += propose_from_terrain(checker)
    wanted = 0
    if (SITE_DEF_DIR / f"{args.site}.json").exists():
        site = load_site(args.site)
        wanted = len(site.routes)
        circuits = curated_routes(site, checker)
        routes += circuits
        wanted -= len(circuits)
    path = site_dir / "sports" / "paragliding" / "routes.json"
    path.write_text(
        json.dumps(routes_document(args.site, routes, wind), indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    for r in routes:
        print(
            f"{r['id']}: level {r['level']}, {r['distance_m'] / 1000:.1f} km, "
            f"{r['climbs_needed']} climbs, glide {r['required_glide']}"
        )
    missing = {1, 2, 3} - {r["level"] for r in routes}
    if missing:
        print(f"No reachable route for level {sorted(missing)}")
    return 1 if missing or wanted else 0


if __name__ == "__main__":
    raise SystemExit(main())
