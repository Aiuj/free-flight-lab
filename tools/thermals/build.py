"""Write the thermal file of a site from its terrain and, if there are any, its flights (P3T-B).

Usage:
    uv run python -m tools.thermals.build --site romaniere-barres-rouges

Writes `sites/<id>/thermal/thermals.json`, which the simulation loads, and a map picture beside it.
Flights come from `%WINDSIM_PRIVATE%/tracks/<site>/`. Only places backed by at least 5 flights of
3 pilots go into the site file. With flights, a report on days kept aside is written to the private
folder (P3T-B4).
"""

from __future__ import annotations

import argparse
import hashlib
import json
from collections.abc import Sequence
from pathlib import Path

import numpy as np

from tools.igc.batch import Flight, import_folder, private_root, require_outside_repo
from tools.site_pipeline.site_def import DEFAULT_SITE_ID, SITE_DEF_DIR, SITES_DIR, load_site
from tools.site_pipeline.terrain import TerrainProvider
from tools.thermals.climbs import Climb, detect_climbs
from tools.thermals.grid import HeightGrid
from tools.thermals.model import build_sources, publishable, rebuild_columns, solar_hour
from tools.thermals.potential import (
    GRID_M,
    PotentialMap,
    heating_from_landcover,
    known_sources,
    potential_map,
    terrain_sources,
)

MAIN_COUNT = 5
MAIN_REACH_M = 1800.0
FAR_COUNT = 30  # Terrain sources of a site with a far area, and how far apart they are
FAR_SPACING_M = 1100.0
HOLD_OUT_EVERY = 4  # One flying day in four is kept aside
HIT_RADIUS_M = 200.0

_FIELDS = (
    "id main east_m north_m ground_m radius_m strength_p50_ms strength_p90_ms top_alt_m share "
    "months hours wind_sectors_deg confidence flights pilots"
).split()


def site_sources(
    observed: Sequence[dict],
    pot: PotentialMap,
    known: Sequence[dict] = (),
    *,
    far: bool = False,
    top_m: float | None = None,
    launch: tuple[float, float] = (0.0, 0.0),
) -> list[dict]:
    """Observed and known places first, then the terrain between them. Marks the main ones."""
    given = [dict(s) for s in observed] + [dict(s) for s in known]
    size = {"count": FAR_COUNT, "spacing_m": FAR_SPACING_M} if far else {}
    sources = given + terrain_sources(pot, given, top_m=top_m, **size)
    # Main thermals are those a pilot can rely on. A flown place counts more than a guess, and one
    # near the launch can be reached without another climb first.
    reach = [float(np.hypot(s["east_m"] - launch[0], s["north_m"] - launch[1])) for s in sources]
    ranked = sorted(
        (i for i in range(len(sources)) if reach[i] < MAIN_REACH_M),
        key=lambda i: (
            sources[i]["confidence"] != "observed",
            0.25e-3 * reach[i] - sources[i].get("potential", sources[i]["share"]),
            i,
        ),
    )
    main = set(ranked[:MAIN_COUNT]) | {i for i, s in enumerate(sources) if s in known}
    for i, s in enumerate(sources):
        s["main"] = i in main
    return [{k: s[k] for k in _FIELDS} for s in sources]


def thermals_document(site_id: str, sources: Sequence[dict], flights: int) -> dict:
    observed = sum(s["confidence"] == "observed" for s in sources)
    return {
        "schema_version": 0,
        "site_id": site_id,
        "status": "estimate",
        "provenance": {
            "generator": "tools.thermals.build",
            "observed_sources": observed,
            "terrain_sources": len(sources) - observed,
            "flights_analysed": flights,
            "note": "Terrain sources come from sun, slope and land cover. No flight confirms them.",
        },
        "sources": list(sources),
    }


def write_json(path: Path, document: dict) -> str:
    path.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps(document, indent=2) + "\n"
    path.write_text(text, encoding="utf-8", newline="\n")
    return hashlib.sha256(text.encode()).hexdigest()


def _in_sector(deg: float, sectors: Sequence[Sequence[float]]) -> bool:
    return not sectors or any((deg - a) % 360.0 <= (b - a) % 360.0 for a, b in sectors)


def prediction_report(
    flights: Sequence[Flight],
    climbs: Sequence[Climb],
    heights: HeightGrid,
    pot: PotentialMap,
    lon_deg: float,
) -> dict:
    """Learn from most days, then count the climbs of the other days near a predicted place."""
    days = sorted({f.date.isoformat() for f in flights})
    held = set(days[HOLD_OUT_EVERY - 1 :: HOLD_OUT_EVERY])
    learn_f = [f for f in flights if f.date.isoformat() not in held]
    learn_c = [c for c in climbs if c.date not in held]
    # The private model may use every group. What may be published is counted apart.
    seen = build_sources(learn_f, learn_c, heights, lon_deg)
    published = publishable(seen)
    terrain_only = terrain_sources(pot, [])
    test = rebuild_columns([c for c in climbs if c.date in held], heights)

    def coverage(sources: Sequence[dict], *, conditions: bool = False) -> dict:
        hits = 0
        for c in test:
            for s in sources:
                gap = np.hypot(c.trigger_x - s["east_m"], c.trigger_y - s["north_m"])
                if gap > HIT_RADIUS_M:
                    continue
                if conditions and not (
                    s["hours"][0] - 1.0 <= solar_hour(c.climb.utc_s, lon_deg) <= s["hours"][1] + 1.0
                    and _in_sector(c.climb.wind_from_deg, s["wind_sectors_deg"])
                ):
                    continue
                hits += 1
                break
        return {"sources": len(sources), "hits": hits, "misses": len(test) - hits}

    # What luck alone gives: the share of the flown area that lies near a source.
    flown_x = np.concatenate([f.x_m for f in learn_f]) if learn_f else np.zeros(0)
    flown_y = np.concatenate([f.y_m for f in learn_f]) if learn_f else np.zeros(0)
    cells = {(int(a // 100), int(b // 100)) for a, b in zip(flown_x, flown_y, strict=True)}

    def luck(sources: Sequence[dict]) -> float:
        if not cells:
            return 0.0
        near = sum(
            any(
                np.hypot(a * 100 + 50 - s["east_m"], b * 100 + 50 - s["north_m"]) <= HIT_RADIUS_M
                for s in sources
            )
            for a, b in cells
        )
        return round(near / len(cells), 2)

    return {
        "flights": len(flights),
        "pilots": len({f.pilot for f in flights}),
        "days": len(days),
        "days_kept_aside": len(held),
        "climbs_learned": len(learn_c),
        "climbs_tested": len(test),
        "hit_radius_m": HIT_RADIUS_M,
        "all_places": coverage(seen) | {"by_chance": luck(seen)},
        "published_places": coverage(published) | {"by_chance": luck(published)},
        "published_places_and_conditions": coverage(published, conditions=True),
        "terrain_map": coverage(terrain_only) | {"by_chance": luck(terrain_only)},
        "note": "Estimate. With fewer than about 100 thermal flights, treat it as an indication.",
    }


def report_markdown(site_id: str, r: dict) -> str:
    def row(name: str, key: str) -> str:
        c = r[key]
        n = c["hits"] + c["misses"]
        share = f"{100.0 * c['hits'] / n:.0f} %" if n else "-"
        chance = f"{100.0 * c['by_chance']:.0f} %" if "by_chance" in c else "-"
        return f"| {name} | {c['sources']} | {c['hits']} | {c['misses']} | {share} | {chance} |"

    return "\n".join(
        [
            f"# Thermal prediction on days kept aside: {site_id}",
            "",
            f"{r['flights']} flights by {r['pilots']} pilots on {r['days']} days. "
            f"{r['days_kept_aside']} days were kept aside, with {r['climbs_tested']} climbs.",
            "",
            f"A climb counts as predicted when it starts within {r['hit_radius_m']:.0f} m of a place.",
            "*By chance* is the share of the flown area that lies this close to a place.",
            "",
            "| Prediction | Places | Hits | Misses | Coverage | By chance |",
            "|---|---:|---:|---:|---:|---:|",
            row("Every place seen", "all_places"),
            row("Places with 5 flights of 3 pilots", "published_places"),
            row("The same, at the right hour and wind", "published_places_and_conditions"),
            row("Terrain map alone", "terrain_map"),
            "",
            r["note"],
            "",
        ]
    )


def draw_map(
    path: Path, pot: PotentialMap, sources: Sequence[dict], title: str, launch=(0.0, 0.0)
) -> None:
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    grid = pot.grid
    fig, ax = plt.subplots(figsize=(9, 9))
    extent = (grid.xs[0], grid.xs[-1], grid.ys[0], grid.ys[-1])
    shown = ax.imshow(pot.potential, origin="lower", extent=extent, cmap="YlOrRd", vmin=0, vmax=1)
    ax.contour(grid.xs, grid.ys, grid.z, levels=15, colors="0.35", linewidths=0.4)
    for s in sources:
        seen = s["confidence"] == "observed"
        ax.plot(
            s["east_m"],
            s["north_m"],
            "o" if seen else "^",
            color="#1f4e8c",
            ms=9 if s["main"] else 6,
        )
        ax.annotate(
            s["id"],
            (s["east_m"], s["north_m"]),
            xytext=(6, 6),
            textcoords="offset points",
            fontsize=8,
        )
    ax.plot(*launch, "ks", ms=6)
    ax.annotate("launch", launch, xytext=(6, -12), textcoords="offset points", fontsize=8)
    ax.set(xlabel="East (m)", ylabel="North (m)", title=title)
    fig.colorbar(shown, ax=ax, shrink=0.75, label="Thermal potential (estimate)")
    fig.savefig(path, dpi=110, bbox_inches="tight")
    plt.close(fig)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Thermal file of a site")
    parser.add_argument("--site", default=DEFAULT_SITE_ID)
    parser.add_argument("--month", type=int, default=6)
    parser.add_argument("--tracks", type=Path, help="Default %%WINDSIM_PRIVATE%%/tracks/<site>")
    args = parser.parse_args(argv)
    site_dir = SITES_DIR / args.site
    terrain = TerrainProvider.from_site_dir(site_dir)
    lat, lon = terrain.frame.origin_lat_deg, terrain.frame.origin_lon_deg
    coarse = HeightGrid.from_terrain(terrain, GRID_M)
    pot = potential_map(coarse, heating_from_landcover(site_dir, coarse), lat, args.month)

    observed: list[dict] = []
    flights: list[Flight] = []
    folder = args.tracks or private_root() / "tracks" / args.site
    if folder.is_dir():
        fine = HeightGrid.from_terrain(terrain, 20.0)
        flights = import_folder(folder, terrain).flights
        climbs = [c for f in flights for c in detect_climbs(f)]
        everything = build_sources(flights, climbs, fine, lon)
        observed = publishable(everything)
        reports = require_outside_repo(private_root() / "reports" / args.site)
        write_json(reports / "thermals-all.json", {"sources": everything})
        report = prediction_report(flights, climbs, fine, pot, lon)
        write_json(reports / "prediction.json", report)
        (reports / "prediction.md").write_text(report_markdown(args.site, report), encoding="utf-8")
        print(f"{len(flights)} flights, {len(climbs)} climbs, {len(observed)} places to publish")
    else:
        print("No flights for this site: every source comes from the terrain and is an estimate.")

    known: list[dict] = []
    far = top_m = None
    launch = (0.0, 0.0)
    if (SITE_DEF_DIR / f"{args.site}.json").exists():
        site = load_site(args.site)
        far, top_m = site.far, site.thermal_top_m
        launch = tuple(round(v, 2) + 0.0 for v in site.launch_xy)
        known = known_sources(pot, site.thermal_places, top_m)
    sources = site_sources(observed, pot, known, far=far is not None, top_m=top_m, launch=launch)
    out = site_dir / "thermal"
    digest = write_json(out / "thermals.json", thermals_document(args.site, sources, len(flights)))
    draw_map(
        out / "thermals.png", pot, sources, f"{args.site}: thermal sources (estimates)", launch
    )
    print(f"{len(sources)} sources written, sha256 {digest[:12]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
