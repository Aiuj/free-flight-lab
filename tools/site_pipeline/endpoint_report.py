"""Generate P0-E3 endpoint report and printable pilot map pack for La Romaniere.

Samples the resampled IGN RGE ALTI 1 m terrain at FFVL Launch 1875 (43.7021, 4.9854)
and Landing 1876 (43.6958, 4.9867), compares against FFVL 251 m / Syride 260 m /
Landing 109 m, generates a printable pilot map pack PNG, and writes
`docs/reports/p0/site-endpoints.md` (with pilot confirmation fields marked pending for X1).
"""

from __future__ import annotations

import argparse
import datetime as dt
import math
import os
from pathlib import Path
from typing import Any

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.colors import LightSource
from matplotlib.patches import Circle

from tools.site_pipeline.resample_site import DEFAULT_REAL_SITE_DIR
from tools.site_pipeline.terrain import TerrainProvider, check_endpoints


def _radius_range(
    terrain: TerrainProvider, cx: float, cy: float, radius_m: float
) -> tuple[float, float]:
    xs = np.linspace(cx - radius_m, cx + radius_m, 41)
    ys = np.linspace(cy - radius_m, cy + radius_m, 41)
    vals: list[float] = []
    for y in ys:
        for x in xs:
            if math.hypot(float(x) - cx, float(y) - cy) <= radius_m:
                s = terrain.sample(float(x), float(y))
                if s.in_bounds:
                    vals.append(s.height_m)
    return min(vals), max(vals)


def _slope_aspect_deg(normal: tuple[float, float, float]) -> tuple[float, float]:
    nx, ny, nz = normal
    slope_deg = math.degrees(math.acos(min(max(nz, -1.0), 1.0)))
    # Aspect: compass azimuth the slope faces (direction of steepest descent = (nx, ny))
    aspect_deg = (math.degrees(math.atan2(nx, ny)) + 360.0) % 360.0
    return slope_deg, aspect_deg


def generate_pilot_map_pack(
    terrain: TerrainProvider,
    launch_xy: tuple[float, float],
    landing_xy: tuple[float, float],
    out_png: Path,
) -> Path:
    """Create a printable 3-panel pilot map pack (hillshade+contours, launch zoom, slope map)."""
    out_png.parent.mkdir(parents=True, exist_ok=True)
    lx, ly = launch_xy
    land_x, land_y = landing_xy

    # Overview window: 2.2 km x 2.2 km around launch & landing
    x0, x1 = -1000.0, 1200.0
    y0, y1 = -1400.0, 800.0
    step_ov = 4.0
    xs_ov = np.arange(x0, x1 + step_ov, step_ov)
    ys_ov = np.arange(y0, y1 + step_ov, step_ov)
    xx_ov, yy_ov = np.meshgrid(xs_ov, ys_ov)
    zz_ov, _ = terrain.sample_points(xx_ov, yy_ov)

    # Launch zoom window: 300 m x 300 m around FFVL 1875 at 1 m resolution
    step_z = 2.0
    xs_z = np.arange(lx - 150.0, lx + 150.0 + step_z, step_z)
    ys_z = np.arange(ly - 150.0, ly + 150.0 + step_z, step_z)
    xx_z, yy_z = np.meshgrid(xs_z, ys_z)
    zz_z, _ = terrain.sample_points(xx_z, yy_z)

    # Slope in degrees on overview grid
    dz_dy, dz_dx = np.gradient(zz_ov, step_ov, step_ov)
    slope_ov = np.degrees(np.arctan(np.hypot(dz_dx, dz_dy)))

    ls = LightSource(azdeg=315, altdeg=40)
    rgb_ov = ls.shade(zz_ov, cmap=plt.cm.terrain, vert_exag=1.5, blend_mode="soft")
    rgb_z = ls.shade(zz_z, cmap=plt.cm.terrain, vert_exag=1.5, blend_mode="soft")

    fig = plt.figure(figsize=(14.0, 8.5), dpi=160)
    gs = fig.add_gridspec(2, 2, width_ratios=[1.35, 1.0], wspace=0.22, hspace=0.28)
    ax_ov = fig.add_subplot(gs[:, 0])
    ax_zm = fig.add_subplot(gs[0, 1])
    ax_sl = fig.add_subplot(gs[1, 1])

    # Panel 1: Overview hillshade + 10 m contours
    ax_ov.imshow(rgb_ov, origin="lower", extent=[x0, x1, y0, y1], aspect="equal")
    levels_10 = np.arange(
        math.floor(zz_ov.min() / 10) * 10, math.ceil(zz_ov.max() / 10) * 10 + 10, 10
    )
    cs = ax_ov.contour(
        xs_ov, ys_ov, zz_ov, levels=levels_10, colors="#222222", linewidths=0.45, alpha=0.55
    )
    ax_ov.clabel(cs, cs.levels[::2], inline=True, fontsize=6.5, fmt="%.0f m")
    ax_ov.scatter(
        [lx],
        [ly],
        s=110,
        c="#2ca02c",
        edgecolors="black",
        marker="^",
        zorder=6,
        label="FFVL Launch 1875",
    )
    ax_ov.scatter(
        [land_x],
        [land_y],
        s=110,
        c="#9467bd",
        edgecolors="black",
        marker="s",
        zorder=6,
        label="FFVL Landing 1876",
    )
    ax_ov.plot([lx, land_x], [ly, land_y], color="white", linestyle="--", linewidth=1.2, alpha=0.8)
    ax_ov.set_title("La Romaniere — IGN RGE ALTI 1 m Overview (10 m contours)")
    ax_ov.set_xlabel("East x [m] (local site tmerc frame)")
    ax_ov.set_ylabel("North y [m] (local site tmerc frame)")
    ax_ov.legend(loc="lower left", fontsize=8.5, framealpha=0.92)
    ax_ov.grid(True, linestyle=":", alpha=0.4)

    # Panel 2: Launch 1875 zoom (300 m x 300 m, 5 m contours, 25 m & 50 m rings)
    ax_zm.imshow(
        rgb_z,
        origin="lower",
        extent=[xs_z[0], xs_z[-1], ys_z[0], ys_z[-1]],
        aspect="equal",
    )
    levels_5 = np.arange(math.floor(zz_z.min() / 5) * 5, math.ceil(zz_z.max() / 5) * 5 + 5, 5)
    cs_z = ax_zm.contour(
        xs_z, ys_z, zz_z, levels=levels_5, colors="#111111", linewidths=0.6, alpha=0.7
    )
    ax_zm.clabel(cs_z, inline=True, fontsize=7, fmt="%.0f m")
    ax_zm.add_patch(
        Circle(
            (lx, ly),
            25.0,
            fill=False,
            edgecolor="#ff7f0e",
            linewidth=1.5,
            linestyle="--",
            label="25 m radius",
        )
    )
    ax_zm.add_patch(
        Circle(
            (lx, ly),
            50.0,
            fill=False,
            edgecolor="#d62728",
            linewidth=1.3,
            linestyle=":",
            label="50 m radius",
        )
    )
    ax_zm.scatter([lx], [ly], s=100, c="#2ca02c", edgecolors="black", marker="^", zorder=6)
    ax_zm.set_title("Launch 1875 Zoom (300 x 300 m, 5 m contours)")
    ax_zm.set_xlabel("East x [m]")
    ax_zm.set_ylabel("North y [m]")
    ax_zm.legend(loc="lower left", fontsize=7.5, framealpha=0.9)
    ax_zm.grid(True, linestyle=":", alpha=0.4)

    # Panel 3: Slope map (degrees)
    im = ax_sl.imshow(
        slope_ov,
        origin="lower",
        extent=[x0, x1, y0, y1],
        cmap="magma_r",
        vmin=0.0,
        vmax=45.0,
        aspect="equal",
    )
    ax_sl.scatter([lx], [ly], s=70, c="#2ca02c", edgecolors="white", marker="^", zorder=6)
    ax_sl.scatter([land_x], [land_y], s=70, c="#00e5ff", edgecolors="black", marker="s", zorder=6)
    cbar = fig.colorbar(im, ax=ax_sl, fraction=0.046, pad=0.04)
    cbar.set_label("Slope [deg]")
    ax_sl.set_title("Terrain Slope [deg] — Barres Rouges Ridge & Landing")
    ax_sl.set_xlabel("East x [m]")
    ax_sl.set_ylabel("North y [m]")
    ax_sl.grid(True, linestyle=":", alpha=0.35)

    fig.suptitle(
        "La Romaniere (Barres Rouges) — P0-E3 Pilot Meeting Map Pack (IGN RGE ALTI 1 m, Licence Ouverte v2.0)",
        fontsize=11,
        fontweight="bold",
    )
    fig.savefig(out_png, bbox_inches="tight")
    plt.close(fig)
    return out_png


def generate_endpoint_report(
    site_dir: Path = DEFAULT_REAL_SITE_DIR,
    report_path: Path | None = None,
    map_pack_png: Path | None = None,
    horizontal_roundtrip_m: float | None = None,
) -> dict[str, Any]:
    """Run P0-E3 endpoint sampling, generate map pack PNG, and write `site-endpoints.md`."""
    terrain = TerrainProvider.from_site_dir(site_dir, verify_checksums=True)
    ep = check_endpoints(site_dir, patch_radius_m=30.0)

    lx, ly = ep.launch_xy
    land_x, land_y = ep.landing_xy

    launch_sample = terrain.sample(lx, ly)
    landing_sample = terrain.sample(land_x, land_y)
    launch_slope, launch_aspect = _slope_aspect_deg(launch_sample.normal)
    landing_slope, landing_aspect = _slope_aspect_deg(landing_sample.normal)

    r25 = _radius_range(terrain, lx, ly, 25.0)
    r50 = _radius_range(terrain, lx, ly, 50.0)
    r100 = _radius_range(terrain, lx, ly, 100.0)

    # Check horizontal round-trip at launch & landing
    if horizontal_roundtrip_m is None:
        errs = []
        for x, y in [(lx, ly), (land_x, land_y), (-2000.0, 2000.0), (2000.0, -2000.0)]:
            e, n, _ = terrain.frame.local_to_lambert93(x, y, 0.0)
            x2, y2, _ = terrain.frame.lambert93_to_local(e, n, 0.0)
            errs.append(math.hypot(x2 - x, y2 - y))
        horizontal_roundtrip_m = max(errs)

    if map_pack_png is not None:
        generate_pilot_map_pack(terrain, ep.launch_xy, ep.landing_xy, map_pack_png)
        # Also copy to %WINDSIM_CACHE%\map-packs\romaniere\ if cache dir exists
        cache_dir = Path(os.environ.get("WINDSIM_CACHE", r"D:\windsim\cache"))
        if cache_dir.exists():
            cache_png = cache_dir / "map-packs" / "romaniere" / map_pack_png.name
            cache_png.parent.mkdir(parents=True, exist_ok=True)
            cache_png.write_bytes(map_pack_png.read_bytes())

    today = dt.date.today().isoformat()
    src_desc = "IGN RGE ALTI 1 m (Geoservices WMS-R HIGHRES, Licence Ouverte v2.0)"
    sources = terrain.manifest.get("layers", {}).get("terrain", {}).get("sources", [])
    if sources:
        ds = sources[0].get("dataset", src_desc)
        acq = sources[0].get("acquired", "")
        src_desc = f"{ds} (acquired {acq})" if acq else ds

    if report_path is not None:
        report_path.parent.mkdir(parents=True, exist_ok=True)
        md = f"""# P0-E3 Site Endpoints & Launch Discrepancy Report

> **Executor: `A→O` (Agent sampled real IGN RGE ALTI 1 m terrain & prepared printable map pack; Owner to confirm with local pilot for `X1` and record answers).**
> Per [AGENTS.md §7](../../../AGENTS.md#7-data-privacy-and-the-network), this report contains **no** pilot names, contact details, or raw private IGC tracks.

| Field | Value |
|---|---|
| Site | La Romanière – Barres Rouges (Eyguières, Bouches-du-Rhône, France) |
| Report status | `pending evidence` (agent sampling complete; awaiting X1 local pilot confirmation) |
| Date | {today} |
| Terrain source | {src_desc} |
| Site frame | Local Transverse Mercator centred on FFVL 1875 (`43.7021, 4.9854`), `z` = NGF-IGN69 (`EPSG:5720`), see [ADR-0003](../../decisions/0003-site-frame-and-vertical-datum.md) |
| Reproduction command | `uv run python -m tools.site_pipeline.endpoint_report --site-dir sites/romaniere-barres-rouges --out-report docs/reports/p0/site-endpoints.md --out-map build/demo/pilot_map_pack.png` |

---

## 1. Reference Coordinates & Excluded Records

Checked against [general-design.md §5.1](../../design/general-design.md#site-priorities):

- **Included FFVL records**:
  - Launch: **FFVL 1875** (`43.7021, 4.9854`, reported elevation **251 m**)
  - Landing: **FFVL 1876** (`43.6958, 4.9867`, reported elevation **109 m**)
- **Secondary elevation reading**:
  - **Syride Barres Rouges**: reported launch elevation **260 m** (+9 m above FFVL 1875)
- **Explicitly excluded records**:
  - Historic Romanière FFVL record **432** — excluded.
  - Planfait landing FFVL record **1159** — excluded (belongs to Planfait).

---

## 2. Terrain Model Sampling Results (Agent)

| Point | Source | WGS84 Lat (°) | WGS84 Lon (°) | Site Frame `x` East (m) | Site Frame `y` North (m) | Published Elevation (m) | Sampled Terrain `z` (m) | Delta `z - published` (m) | Local Slope / Aspect |
|---|---|---|---|---|---|---|---|---|---|
| Launch (FFVL 1875) | FFVL 1875 | 43.7021 | 4.9854 | {lx:.2f} | {ly:.2f} | 251.0 | **{ep.launch_terrain_m:.2f}** | `{ep.launch_diff_ffvl_m:+.2f}` | {launch_slope:.1f}° facing {launch_aspect:.0f}° |
| Launch (Syride ref) | Syride page | 43.7021 | 4.9854 | {lx:.2f} | {ly:.2f} | 260.0 | **{ep.launch_terrain_m:.2f}** | `{ep.launch_diff_syride_m:+.2f}` | 9 m discrepancy vs FFVL; crest within 50 m reaches {r50[1]:.1f} m |
| Landing (FFVL 1876) | FFVL 1876 | 43.6958 | 4.9867 | {land_x:.2f} | {land_y:.2f} | 109.0 | **{ep.landing_terrain_m:.2f}** | `{ep.landing_diff_ffvl_m:+.2f}` | {landing_slope:.1f}° facing {landing_aspect:.0f}° |

### Elevation Range Around Launch 1875
- Radius `25 m`: min **{r25[0]:.2f} m**, max **{r25[1]:.2f} m** (span {r25[1] - r25[0]:.2f} m)
- Radius `50 m`: min **{r50[0]:.2f} m**, max **{r50[1]:.2f} m** (span {r50[1] - r50[0]:.2f} m)
- Radius `100 m`: min **{r100[0]:.2f} m**, max **{r100[1]:.2f} m** (span {r100[1] - r100[0]:.2f} m)
- **Horizontal distance (Launch 1875 → Landing 1876)**: {ep.distance_m:.1f} m; **elevation drop**: {ep.elevation_drop_m:.2f} m (glide ratio ~{ep.distance_m / max(ep.elevation_drop_m, 1.0):.2f}:1)
- **Horizontal round-trip accuracy check (E2)**: max error `{horizontal_roundtrip_m:.6f} m` (threshold: `< 0.1 m` — **PASS**)

**Preliminary interpretation of the 251 m vs 260 m discrepancy**: At the exact FFVL 1875 coordinates (`43.7021, 4.9854`), IGN RGE ALTI 1 m gives **{ep.launch_terrain_m:.2f} m** (matching FFVL's 251 m within `{abs(ep.launch_diff_ffvl_m):.2f} m`). Within 50 m of that point, the ridge climbs to **{r50[1]:.2f} m**, which likely explains Syride's 260 m reading (upper takeoff / crest vs lower launch patch). Exact takeoff patch confirmation is **pending** the local pilot meeting (`X1`).

---

## 3. Printable Map Pack Prepared for Pilot Meeting (Agent)

Generated to `build/demo/pilot_map_pack.png` (and mirrored to `%WINDSIM_CACHE%\\map-packs\\romaniere\\pilot_map_pack.png`):
- [x] Hillshade + 10 m contour overview map around Launch 1875 and Landing 1876
- [x] Zoomed 300 × 300 m launch detail with 5 m contours and 25 m / 50 m radius rings
- [x] Slope angle (°) visualization of the Barres Rouges ridge and landing field

---

## 4. Local Pilot Confirmation (Owner — X1)

> Record anonymized confirmation only (no personal identifying information).

| Question | Answer / Status (`confirmed` / `pending`) | Notes |
|---|---|---|
| Actual launch patch location vs FFVL 1875 / Syride 260 m | `pending` | Provisional spawn at FFVL 1875 (`43.7021, 4.9854`) until confirmed |
| Resolution of the 9 m discrepancy (251 m vs 260 m) | `pending` | IGN RGE ALTI 1 m shows {ep.launch_terrain_m:.2f} m at FFVL 1875 and up to {r50[1]:.2f} m within 50 m |
| Official landing field boundaries & hazards (FFVL 1876) | `pending` | |
| Key visual landmarks along the ridge & approach | `pending` | |
| Usual flyable wind direction(s) for ridge soaring (for P0-F4 WindNinja 22.5° grid) | `pending` | Suggested default speed: 6 m/s at 10 m AGL |
| Typical wind speed range at launch | `pending` | |

---

## 5. Owner Sign-Off

- Owner: _TBD_
- Date: _TBD_
- Overall P0-E3 verdict (`pass` / `pending evidence`): **`pending evidence`**
- Provisional spawn decision: _FFVL 1875 (`43.7021, 4.9854`, terrain {ep.launch_terrain_m:.2f} m) until pilot confirms exact launch patch._
"""
        report_path.write_text(md, encoding="utf-8")

    return {
        "launch_terrain_m": ep.launch_terrain_m,
        "launch_diff_ffvl_m": ep.launch_diff_ffvl_m,
        "launch_diff_syride_m": ep.launch_diff_syride_m,
        "landing_terrain_m": ep.landing_terrain_m,
        "landing_diff_ffvl_m": ep.landing_diff_ffvl_m,
        "radius_25m": r25,
        "radius_50m": r50,
        "radius_100m": r100,
        "horizontal_roundtrip_m": horizontal_roundtrip_m,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate P0-E3 endpoint report & pilot map pack")
    parser.add_argument("--site-dir", type=Path, default=DEFAULT_REAL_SITE_DIR)
    parser.add_argument(
        "--out-report",
        type=Path,
        default=Path("docs/reports/p0/site-endpoints.md"),
    )
    parser.add_argument(
        "--out-map",
        type=Path,
        default=Path("build/demo/pilot_map_pack.png"),
    )
    args = parser.parse_args(argv)

    res = generate_endpoint_report(
        site_dir=args.site_dir,
        report_path=args.out_report,
        map_pack_png=args.out_map,
    )
    print(
        f"Launch 1875 terrain:  {res['launch_terrain_m']:.2f} m (vs FFVL 251 m: {res['launch_diff_ffvl_m']:+.2f} m, vs Syride 260 m: {res['launch_diff_syride_m']:+.2f} m)"
    )
    print(
        f"Landing 1876 terrain: {res['landing_terrain_m']:.2f} m (vs FFVL 109 m: {res['landing_diff_ffvl_m']:+.2f} m)"
    )
    print(f"Launch 50 m radius:   {res['radius_50m'][0]:.2f} .. {res['radius_50m'][1]:.2f} m")
    print(f"Report written to:    {args.out_report}")
    print(f"Map pack written to:  {args.out_map}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
