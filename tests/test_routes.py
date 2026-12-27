"""Route rating and proposals (P3T-D1, P3T-D2)."""

from __future__ import annotations

import json
import math

import numpy as np
import pytest

from tools.igc.batch import REPO_ROOT, Flight
from tools.routes.propose import propose_from_flights, propose_from_terrain, routes_document
from tools.routes.rating import (
    RouteChecker,
    Wind,
    apply_rating,
    level_for,
    load_checker,
    main,
    shortest_path,
)
from tools.thermals.grid import HeightGrid
from tools.thermals.synthetic import SyntheticDay, TrueThermal, fly

SITE = REPO_ROOT / "tests" / "fixtures" / "sites" / "romaniere-synthetic"


def _tp(kind: str, east: float, north: float, radius: float = 100.0) -> dict:
    return {
        "name": kind,
        "kind": kind,
        "east_m": east,
        "north_m": north,
        "ground_m": 0.0,
        "radius_m": radius,
    }


def _source(name: str, east: float, north: float, *, main: bool = True) -> dict:
    return {
        "id": name,
        "main": main,
        "east_m": east,
        "north_m": north,
        "ground_m": 100.0,
        "top_alt_m": 1300.0,
    }


@pytest.fixture
def flat() -> HeightGrid:
    """Flat ground at 100 m with a launch hill of 200 m at the origin."""
    axis = np.arange(-6000.0, 6001.0, 40.0)
    xx, yy = np.meshgrid(axis, axis)
    return HeightGrid(-6000.0, -6000.0, 40.0, 100.0 + 200.0 * np.exp(-(xx**2 + yy**2) / 150.0**2))


def test_levels():
    assert level_for(1200.0, 0, 4.0) == 1
    assert level_for(1200.0, 0, 7.5) == 2
    assert level_for(4000.0, 2, 5.0) == 2
    assert level_for(8000.0, 3, 5.0) == 3
    assert level_for(40000.0, 6, 5.0) == 4


def test_shortest_path_cuts_the_cylinders():
    tps = [_tp("start", 0, 0), _tp("turnpoint", 1000, 0, 200.0), _tp("goal", 0, 0, 100.0)]
    pts = shortest_path(tps)
    assert pts[1] == pytest.approx([800.0, 0.0])
    assert pts[2] == pytest.approx([100.0, 0.0])
    through = shortest_path([_tp("start", 0, 0), _tp("turnpoint", 500, 50), _tp("goal", 1000, 0)])
    assert through[1][1] == pytest.approx(0.0, abs=1e-6)  # Flying straight through is enough


def test_climbs_glide_and_reach(flat):
    route = {
        "turnpoints": [_tp("start", 0, 0), _tp("turnpoint", 1500, 0), _tp("goal", 0, -600)],
    }
    calm = Wind(180.0, 0.0)
    alone = RouteChecker(flat, [], (0.0, -600.0), calm).rate(route)
    assert not alone.reachable
    assert "turnpoint" in alone.problems[0]

    helped = RouteChecker(flat, [_source("a", 50.0, 0.0)], (0.0, -600.0), calm).rate(route)
    assert helped.reachable and helped.climbs == ["a"] and helped.level == 2
    assert 0.0 < helped.required_glide < 6.2

    # A thermal that is not a main one cannot be planned on.
    weak = RouteChecker(flat, [_source("a", 50.0, 0.0, main=False)], (0.0, -600.0), calm)
    assert not weak.rate(route).reachable

    # Against a strong wind the same leg is out of reach.
    windy = RouteChecker(flat, [_source("a", 50.0, 0.0)], (0.0, -600.0), Wind(90.0, 8.0))
    assert not windy.rate(route).reachable


def test_landing_must_stay_in_reach(flat):
    """The leg itself works, but its far end is too far from the landing."""
    away = {"turnpoints": [_tp("start", 0, 0), _tp("turnpoint", 3300, 0), _tp("goal", -1500, 0)]}
    checker = RouteChecker(
        flat, [_source("a", 0.0, 0.0), _source("b", 3300.0, 0.0)], (-1500.0, 0.0), Wind(180, 0)
    )
    rating = checker.rate(away)
    assert not rating.reachable and "landing" in rating.problems[0]


def test_ridge_in_the_way(flat):
    axis_x = np.abs(flat.xs[None, :] - 800.0)
    wall = HeightGrid(
        flat.x_min, flat.y_min, flat.step_m, np.maximum(flat.z, np.where(axis_x < 60, 1200, 0))
    )
    route = {"turnpoints": [_tp("start", 0, 0), _tp("turnpoint", 1500, 0), _tp("goal", 0, -600)]}
    rating = RouteChecker(wall, [_source("a", 0.0, 0.0)], (0.0, -600.0), Wind(180, 0)).rate(route)
    assert not rating.reachable and "ground" in rating.problems[0]


def test_hand_written_route_gets_a_level(tmp_path, capsys):
    source = SITE / "sports" / "paragliding" / "routes.json"
    copy = tmp_path / "routes.json"
    copy.write_text(source.read_text(encoding="utf-8"), encoding="utf-8")
    main([str(copy), "--site-dir", str(SITE), "--write"])
    route = json.loads(copy.read_text(encoding="utf-8"))["routes"][0]
    assert route["level"] in (1, 2)
    assert route["distance_m"] > 500.0
    assert "ridge-and-land: level" in capsys.readouterr().out


def test_proposals_are_reachable_and_repeatable():
    checker = load_checker(SITE, Wind())
    routes = propose_from_terrain(checker)
    assert routes
    for route in routes:
        assert route["reachable"] and route["provenance"]["flights"] == 0
        assert route["turnpoints"][0]["kind"] == "start"
        assert route["turnpoints"][-1]["kind"] == "goal"
        again = apply_rating(route, checker.rate(route))
        assert again["level"] == route["level"]
        assert set(route["climbs"]) <= set(checker.sure)
    assert json.dumps(propose_from_terrain(checker)) == json.dumps(routes)
    assert routes_document("x", routes, Wind())["status"] == "estimate"


def test_flown_pattern_needs_enough_pilots():
    checker = load_checker(SITE, Wind())
    west = checker.sources["west-spur"]
    truth = [TrueThermal(west["east_m"], west["north_m"], 75.0, 3.2, 1350.0)]
    flights = []
    for i in range(6):
        import datetime as dt

        day = SyntheticDay(dt.date(2026, 6, 1 + i), 180.0, 1.5 + 0.2 * i, 12.0)
        track = fly(day, truth, [0], checker.heights, np.random.default_rng(i))
        flights.append(Flight(i + 1, 1 + i % 3, day.date, *track))
    routes = propose_from_flights(checker, flights)
    assert len(routes) == 1
    assert routes[0]["provenance"] == {
        "generator": "tools.routes.propose",
        "basis": "flights",
        "flights": 6,
        "pilots": 3,
    }
    middle = routes[0]["turnpoints"][1]
    assert math.hypot(middle["east_m"] - west["east_m"], middle["north_m"] - west["north_m"]) < 1.0
    two_pilots = [
        Flight(f.flight, 1 + f.pilot % 2, f.date, f.utc_s, f.x_m, f.y_m, f.z_m) for f in flights
    ]
    assert propose_from_flights(checker, two_pilots) == []
