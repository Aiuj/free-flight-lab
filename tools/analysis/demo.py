"""Working Initial Phase 0 Demo — Free Flight Lab (La Romaniere synthetic).

Runnable via:
    uv run python -m tools.analysis.demo --out build/demo

Demonstrates:
1. Georeferenced synthetic La Romaniere terrain (.r16 tiles + manifest v0) and endpoint check.
2. Synthetic terrain-following ridge wind field (.wsgrid v0, explicitly labelled synthetic).
3. Deterministic 6-DOF rigid-body paraglider flights (all performance metrics labelled estimate):
   (a) Still-air trim glide from FFVL launch 1875 to touchdown near landing 1876.
   (b) Ridge-soaring pass in the synthetic ridge wind field with timed brake/weight-shift turns.
4. JSONL v0 recording and exact 64-bit FNV-1a replay hash verification at every checkpoint.
5. Synthetic IGC track parsing and projection onto the same terrain.
6. Publication-quality plots and structured CSV/JSONL/JSON outputs.
"""

from __future__ import annotations

import argparse
import csv
import json
import math
from pathlib import Path
from typing import Any

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.colors import LightSource

from tools.analysis.paraglider_sim import (
    ParagliderSim,
    QuantizedCommand,
    TimedCommand,
    replay_recording,
    run_and_record,
    snapshot_to_flat_dict,
    zero_wind,
)
from tools.igc.fixtures_gen import DEFAULT_IGC_FIXTURES_DIR
from tools.igc.parser import parse_igc_file
from tools.igc.site_track import project_track_to_site
from tools.site_pipeline.synthetic_site import DEFAULT_SYNTHETIC_SITE_DIR
from tools.site_pipeline.terrain import TerrainProvider, check_endpoints
from tools.windninja.synthetic_ridge import DEFAULT_SYNTHETIC_WIND_PATH
from tools.windninja.wsgrid import WsGrid


def _write_trace_csv(path: Path, snapshots: list[Any]) -> None:
    if not snapshots:
        return
    rows = [snapshot_to_flat_dict(s) for s in snapshots]
    with path.open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        writer.writeheader()
        writer.writerows(rows)


def _plot_terrain_and_tracks(
    out_path: Path,
    terrain: TerrainProvider,
    launch_xy: tuple[float, float],
    landing_xy: tuple[float, float],
    glide_snaps: list[Any],
    soar_snaps: list[Any],
    igc_site_track: Any,
) -> None:
    xs, ys, zz = terrain.elevation_grid(step_m=15.0)
    ls = LightSource(azdeg=315, altdeg=42)
    rgb = ls.shade(zz, cmap=plt.cm.terrain, vert_exag=1.8, blend_mode="soft")

    fig, ax = plt.subplots(figsize=(9.5, 8.0), dpi=150)
    ax.imshow(
        rgb,
        origin="lower",
        extent=[xs[0], xs[-1], ys[0], ys[-1]],
        aspect="equal",
    )
    contours = ax.contour(
        xs,
        ys,
        zz,
        levels=np.arange(110, 270, 15),
        colors="#222222",
        linewidths=0.55,
        alpha=0.55,
    )
    ax.clabel(contours, inline=True, fontsize=7, fmt="%.0f m")

    gx = [s.position_m[0] for s in glide_snaps]
    gy = [s.position_m[1] for s in glide_snaps]
    sx = [s.position_m[0] for s in soar_snaps]
    sy = [s.position_m[1] for s in soar_snaps]

    ax.plot(
        igc_site_track.x_m,
        igc_site_track.y_m,
        color="#ff7f0e",
        linewidth=2.2,
        linestyle="--",
        label="Synthetic IGC track (GNSS, landing-anchored)",
    )
    ax.plot(gx, gy, color="#1f77b4", linewidth=2.4, label="Sim: still-air trim glide (estimate)")
    ax.plot(sx, sy, color="#d62728", linewidth=2.4, label="Sim: synthetic ridge soaring (estimate)")

    ax.scatter(
        [launch_xy[0]],
        [launch_xy[1]],
        s=90,
        c="#2ca02c",
        edgecolors="black",
        marker="^",
        zorder=6,
        label="FFVL Launch 1875 (251 m)",
    )
    ax.scatter(
        [landing_xy[0]],
        [landing_xy[1]],
        s=90,
        c="#9467bd",
        edgecolors="black",
        marker="s",
        zorder=6,
        label="FFVL Landing 1876 (109 m)",
    )
    ax.scatter(
        [gx[-1]],
        [gy[-1]],
        s=85,
        c="#1f77b4",
        edgecolors="white",
        marker="X",
        zorder=7,
        label="Simulated touchdown",
    )

    ax.set_xlim(-650, 650)
    ax.set_ylim(-900, 350)
    ax.set_xlabel("East x [m] (local site tmerc frame)")
    ax.set_ylabel("North y [m] (local site tmerc frame)")
    ax.set_title("La Romaniere (Synthetic P0 Terrain) — Tracks & Simulated Flights")
    ax.legend(loc="lower left", fontsize=8.5, framealpha=0.92)
    ax.grid(True, linestyle=":", alpha=0.35)
    fig.tight_layout()
    fig.savefig(out_path)
    plt.close(fig)


def _plot_altitude_profile(
    out_path: Path,
    terrain: TerrainProvider,
    glide_snaps: list[Any],
    soar_snaps: list[Any],
    igc_site_track: Any,
) -> None:
    gt = np.array([s.time_s for s in glide_snaps])
    gz = np.array([s.position_m[2] for s in glide_snaps])
    g_terr = np.array(
        [terrain.sample(s.position_m[0], s.position_m[1]).height_m for s in glide_snaps]
    )

    st = np.array([s.time_s for s in soar_snaps])
    sz = np.array([s.position_m[2] for s in soar_snaps])
    s_terr = np.array(
        [terrain.sample(s.position_m[0], s.position_m[1]).height_m for s in soar_snaps]
    )

    fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(9.5, 6.8), dpi=150, sharex=False)

    ax1.fill_between(gt, 80.0, g_terr, color="#c2b280", alpha=0.55, label="Terrain under glide")
    ax1.plot(gt, gz, color="#1f77b4", linewidth=2.2, label="Sim still-air glide (estimate)")
    ax1.plot(
        igc_site_track.time_s,
        igc_site_track.corrected_alt_m,
        color="#ff7f0e",
        linewidth=1.8,
        linestyle="--",
        label="Synthetic IGC descent (GNSS corrected)",
    )
    ax1.set_ylabel("Altitude NGF-IGN69 [m]")
    ax1.set_title("Altitude Profile vs Terrain — Still-Air Glide & Synthetic IGC Descent")
    ax1.set_ylim(85, max(float(np.max(gz)), float(np.max(igc_site_track.corrected_alt_m))) + 25)
    ax1.legend(loc="upper right", fontsize=8.5)
    ax1.grid(True, linestyle=":", alpha=0.45)

    ax2.fill_between(
        st, 80.0, s_terr, color="#c2b280", alpha=0.55, label="Terrain under ridge pass"
    )
    ax2.plot(
        st,
        sz,
        color="#d62728",
        linewidth=2.2,
        label="Sim ridge soaring pass (synthetic wind, estimate)",
    )
    ax2.set_xlabel("Time [s]")
    ax2.set_ylabel("Altitude NGF-IGN69 [m]")
    ax2.set_title("Altitude Profile — Ridge Soaring Pass in Synthetic Ridge Wind Field")
    ax2.set_ylim(85, float(np.max(sz)) + 30)
    ax2.legend(loc="upper right", fontsize=8.5)
    ax2.grid(True, linestyle=":", alpha=0.45)

    fig.tight_layout()
    fig.savefig(out_path)
    plt.close(fig)


def _plot_ridge_wind_transect(
    out_path: Path,
    terrain: TerrainProvider,
    wind_grid: WsGrid,
) -> dict[str, float]:
    """Plot vertical velocity w across windward slope, crest, and lee at 20, 50, 100 m AGL (§6.4)."""
    ys = np.linspace(-600.0, 500.0, 111)
    x_transect = 0.0
    z_terr = np.array([terrain.sample(x_transect, float(y)).height_m for y in ys])

    levels = (20.0, 50.0, 100.0)
    w_profiles: dict[float, np.ndarray] = {}
    for agl in levels:
        ws = [wind_grid.sample_agl(x_transect, float(y), agl)[2] for y in ys]
        w_profiles[agl] = np.array(ws, dtype=np.float64)

    fig, (ax_w, ax_t) = plt.subplots(
        2, 1, figsize=(9.5, 6.2), dpi=150, sharex=True, gridspec_kw={"height_ratios": [1.4, 1.0]}
    )

    colors = {20.0: "#d62728", 50.0: "#1f77b4", 100.0: "#2ca02c"}
    for agl in levels:
        ax_w.plot(
            ys, w_profiles[agl], color=colors[agl], linewidth=2.0, label=f"w at {agl:.0f} m AGL"
        )
    ax_w.axhline(0.0, color="black", linewidth=0.9, linestyle="--")
    ax_w.axvline(0.0, color="#2ca02c", linewidth=1.0, linestyle=":", label="Launch 1875 (y = 0 m)")
    ax_w.set_ylabel("Vertical wind w [m/s]")
    ax_w.set_title(
        f"Ridge Wind Transect (x = 0 m) — {wind_grid.metadata.case_id} "
        f"[generator: {wind_grid.metadata.generator}]"
    )
    ax_w.legend(loc="upper right", fontsize=8.5)
    ax_w.grid(True, linestyle=":", alpha=0.45)

    ax_t.fill_between(ys, 90.0, z_terr, color="#c2b280", alpha=0.7)
    ax_t.plot(ys, z_terr, color="#5c4033", linewidth=1.8)
    ax_t.annotate("Windward slope\n(southerly wind ->)", xy=(-250, 155), fontsize=8.5, ha="center")
    ax_t.annotate("Crest", xy=(35, 255), xytext=(35, 272), fontsize=8.5, ha="center")
    ax_t.annotate("Lee side", xy=(280, 190), fontsize=8.5, ha="center")
    ax_t.set_xlabel("South-to-North position y [m]")
    ax_t.set_ylabel("Terrain [m]")
    ax_t.set_ylim(95, 285)
    ax_t.grid(True, linestyle=":", alpha=0.45)

    fig.tight_layout()
    fig.savefig(out_path)
    plt.close(fig)

    windward_mask = (ys >= -300.0) & (ys <= 0.0)
    lee_mask = (ys >= 100.0) & (ys <= 350.0)
    return {
        "windward_max_w_20m_ms": float(np.max(w_profiles[20.0][windward_mask])),
        "windward_mean_w_50m_ms": float(np.mean(w_profiles[50.0][windward_mask])),
        "lee_min_w_20m_ms": float(np.min(w_profiles[20.0][lee_mask])),
    }


def run_demo(
    out_dir: Path | str = Path("build/demo"),
    *,
    site_dir: Path | str = DEFAULT_SYNTHETIC_SITE_DIR,
    wind_path: Path | str = DEFAULT_SYNTHETIC_WIND_PATH,
    igc_path: Path | str | None = None,
    dt_s: float = 0.01,
) -> dict[str, Any]:
    """Run the complete Phase 0 demo pipeline and write all outputs to `out_dir`."""
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)

    # 1. Load synthetic La Romaniere terrain & check endpoints
    terrain = TerrainProvider.from_site_dir(site_dir)
    endpoints = check_endpoints(site_dir)

    # 2. Load synthetic ridge wind field
    wind_grid = WsGrid.load(wind_path)

    # 3a. Flight A: still-air trim glide from launch 1875 toward landing 1876 until touchdown
    lx, ly = endpoints.launch_xy
    land_x, land_y = endpoints.landing_xy
    heading_to_landing_deg = (math.degrees(math.atan2(land_x - lx, land_y - ly)) + 360.0) % 360.0
    v_init = 9.5
    hdg_rad = math.radians(heading_to_landing_deg)
    vx0 = v_init * math.sin(hdg_rad)
    vy0 = v_init * math.cos(hdg_rad)

    glide_sim = ParagliderSim(
        dt_s=dt_s,
        integrator="rk4",
        wind_fn=zero_wind,
        terrain=terrain,
    )
    glide_sim.set_initial_state(
        position_m=(lx, ly, endpoints.launch_terrain_m + 6.0),
        velocity_ms=(vx0, vy0, -1.1),
        heading_deg=heading_to_landing_deg,
    )

    rec_path = out / "glide_recording.jsonl"
    glide_snaps, glide_checkpoints = run_and_record(
        glide_sim,
        max_ticks=int(240.0 / dt_s),
        schedule=[],
        recording_path=rec_path,
        site_id=str(terrain.manifest["id"]),
        checkpoint_interval=1000,
        trace_stride=max(1, int(round(0.2 / dt_s))),
    )
    _write_trace_csv(out / "glide_trace.csv", glide_snaps)

    # Verify exact replay hash match at every checkpoint
    replay_res = replay_recording(
        rec_path,
        expected_site_id=str(terrain.manifest["id"]),
        wind_fn=zero_wind,
        terrain=terrain,
    )

    # 3b. Flight B: ridge-soaring pass in the synthetic ridge wind field with timed turns
    def ridge_wind_fn(pos_w: np.ndarray, _t: float) -> np.ndarray:
        u, v, w = wind_grid.sample(float(pos_w[0]), float(pos_w[1]), float(pos_w[2]), terrain)
        return np.array([u, v, w], dtype=np.float64)

    soar_sim = ParagliderSim(
        dt_s=dt_s,
        integrator="rk4",
        wind_fn=ridge_wind_fn,
        terrain=terrain,
    )
    # Start over the windward slope crabbing slightly into the southerly wind, then carve S-turns
    start_x, start_y = -240.0, -180.0
    start_z = terrain.height(start_x, start_y) + 55.0
    soar_sim.set_initial_state(
        position_m=(start_x, start_y, start_z),
        velocity_ms=(7.0, 2.0, 0.5),
        heading_deg=120.0,
    )
    soar_schedule = [
        TimedCommand(0.0, QuantizedCommand.from_floats(brake_left=0.1, brake_right=0.1)),
        TimedCommand(16.0, QuantizedCommand.from_floats(brake_right=0.38, weight_shift=0.55)),
        TimedCommand(23.0, QuantizedCommand.from_floats(brake_left=0.1, brake_right=0.1)),
        TimedCommand(36.0, QuantizedCommand.from_floats(brake_left=0.38, weight_shift=-0.55)),
        TimedCommand(43.0, QuantizedCommand.from_floats(brake_left=0.1, brake_right=0.1)),
    ]
    soar_snaps: list[Any] = [soar_sim.snapshot()]
    soar_ticks = int(60.0 / dt_s)
    stride = max(1, int(round(0.2 / dt_s)))
    for _ in range(soar_ticks):
        t_cur = soar_sim.time_s
        cmd = QuantizedCommand()
        for item in soar_schedule:
            if t_cur + 1e-12 >= item.time_s:
                cmd = item.command
            else:
                break
        soar_sim.step(cmd)
        if soar_sim.tick % stride == 0 or soar_sim.touched_down:
            soar_snaps.append(soar_sim.snapshot())
        if soar_sim.touched_down:
            break

    # 4. Parse & project synthetic IGC track onto the same terrain
    igc_file = (
        Path(igc_path) if igc_path is not None else (DEFAULT_IGC_FIXTURES_DIR / "valid_descent.igc")
    )
    igc_track = parse_igc_file(igc_file)
    igc_site_track = project_track_to_site(
        igc_track,
        terrain,
        channel="gnss",
        anchor_landing_terrain=True,
    )

    # 5. Generate plots
    _plot_terrain_and_tracks(
        out / "terrain_and_tracks.png",
        terrain,
        endpoints.launch_xy,
        endpoints.landing_xy,
        glide_snaps,
        soar_snaps,
        igc_site_track,
    )
    _plot_altitude_profile(
        out / "altitude_profile.png",
        terrain,
        glide_snaps,
        soar_snaps,
        igc_site_track,
    )
    transect_stats = _plot_ridge_wind_transect(
        out / "ridge_wind_transect.png",
        terrain,
        wind_grid,
    )

    # Compute summary metrics (all simulated performance figures explicitly marked estimate)
    mid_idx = len(glide_snaps) // 2
    mid_snap = glide_snaps[mid_idx]
    td = glide_sim.touchdown_event
    td_error_m = abs(td.agl_m) if td is not None else float("nan")

    soar_alts = [s.position_m[2] for s in soar_snaps]
    soar_gain_m = max(soar_alts) - soar_alts[0]

    summary: dict[str, Any] = {
        "site_id": terrain.manifest["id"],
        "terrain_generator": terrain.manifest.get("generator", "unknown"),
        "wind_case_id": wind_grid.metadata.case_id,
        "wind_generator": wind_grid.metadata.generator,
        "endpoints": {
            "launch_terrain_m": round(endpoints.launch_terrain_m, 2),
            "launch_ffvl_m": endpoints.launch_ffvl_m,
            "launch_syride_m": endpoints.launch_syride_m,
            "launch_diff_ffvl_m": round(endpoints.launch_diff_ffvl_m, 2),
            "launch_diff_syride_m": round(endpoints.launch_diff_syride_m, 2),
            "landing_terrain_m": round(endpoints.landing_terrain_m, 2),
            "landing_ffvl_m": endpoints.landing_ffvl_m,
            "landing_diff_ffvl_m": round(endpoints.landing_diff_ffvl_m, 2),
        },
        "ridge_wind_transect": {
            "generator": wind_grid.metadata.generator,
            "windward_max_w_20m_ms": round(transect_stats["windward_max_w_20m_ms"], 3),
            "windward_mean_w_50m_ms": round(transect_stats["windward_mean_w_50m_ms"], 3),
            "lee_min_w_20m_ms": round(transect_stats["lee_min_w_20m_ms"], 3),
        },
        "still_air_glide": {
            "status": "estimate",
            "unvalidated": True,
            "duration_s": round(glide_sim.time_s, 2),
            "mid_airspeed_ms_estimate": round(mid_snap.airspeed_ms, 2),
            "mid_sink_ms_estimate": round(mid_snap.vertical_speed_ms, 2),
            "touchdown": td is not None,
            "touchdown_tick": td.tick if td is not None else None,
            "touchdown_agl_error_m": round(td_error_m, 4) if td is not None else None,
            "touchdown_xy_m": (
                [round(td.position_m[0], 2), round(td.position_m[1], 2)] if td is not None else None
            ),
        },
        "ridge_soaring_pass": {
            "status": "estimate",
            "unvalidated": True,
            "duration_s": round(soar_sim.time_s, 2),
            "start_alt_m": round(soar_alts[0], 2),
            "max_alt_m": round(max(soar_alts), 2),
            "altitude_gain_m_estimate": round(soar_gain_m, 2),
            "touchdown": soar_sim.touched_down,
        },
        "replay_verification": {
            "passed": replay_res.passed,
            "checkpoints_verified": replay_res.checkpoints_verified,
            "final_tick": replay_res.final_tick,
            "final_hash_hex": replay_res.final_hash_hex,
            "mismatches": list(replay_res.mismatches),
        },
        "igc_track": {
            "source": igc_track.source_name,
            "valid_fixes": len(igc_track.valid_fixes()),
            "altitude_channel": igc_site_track.altitude_channel,
            "altitude_correction_note": igc_site_track.altitude_correction_note,
            "launch_agl_m": round(float(igc_site_track.height_agl_m[0]), 2),
            "landing_agl_m": round(float(igc_site_track.height_agl_m[-1]), 2),
        },
        "outputs": {
            "glide_trace_csv": str(out / "glide_trace.csv"),
            "glide_recording_jsonl": str(rec_path),
            "terrain_and_tracks_png": str(out / "terrain_and_tracks.png"),
            "altitude_profile_png": str(out / "altitude_profile.png"),
            "ridge_wind_transect_png": str(out / "ridge_wind_transect.png"),
            "demo_summary_json": str(out / "demo_summary.json"),
        },
    }

    (out / "demo_summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return summary


def _print_summary_table(summary: dict[str, Any]) -> None:
    ep = summary["endpoints"]
    rw = summary["ridge_wind_transect"]
    gl = summary["still_air_glide"]
    sr = summary["ridge_soaring_pass"]
    rp = summary["replay_verification"]
    igc = summary["igc_track"]

    rows = [
        ("Site / Terrain", f"{summary['site_id']} (generator: {summary['terrain_generator']})"),
        (
            "Launch 1875 Check",
            f"terrain={ep['launch_terrain_m']:.2f} m | vs FFVL 251 m: {ep['launch_diff_ffvl_m']:+.2f} m "
            f"| vs Syride 260 m: {ep['launch_diff_syride_m']:+.2f} m",
        ),
        (
            "Landing 1876 Check",
            f"terrain={ep['landing_terrain_m']:.2f} m | vs FFVL 109 m: {ep['landing_diff_ffvl_m']:+.2f} m",
        ),
        (
            "Ridge Wind (synthetic)",
            f"windward max w@20m = {rw['windward_max_w_20m_ms']:+.2f} m/s | "
            f"mean w@50m = {rw['windward_mean_w_50m_ms']:+.2f} m/s | lee min w = {rw['lee_min_w_20m_ms']:+.2f} m/s",
        ),
        (
            "Still-Air Glide [estimate]",
            f"dur={gl['duration_s']:.1f} s | V={gl['mid_airspeed_ms_estimate']:.2f} m/s | "
            f"vz={gl['mid_sink_ms_estimate']:.2f} m/s | touchdown_err={gl['touchdown_agl_error_m']:.4f} m",
        ),
        (
            "Ridge Soaring [estimate]",
            f"dur={sr['duration_s']:.1f} s | start={sr['start_alt_m']:.1f} m -> "
            f"max={sr['max_alt_m']:.1f} m (gain {sr['altitude_gain_m_estimate']:+.1f} m)",
        ),
        (
            "Replay Verification",
            f"{'PASS' if rp['passed'] else 'FAIL'} | {rp['checkpoints_verified']} checkpoints | "
            f"final tick {rp['final_tick']} | hash 0x{rp['final_hash_hex']}",
        ),
        (
            "Synthetic IGC Track",
            f"{igc['source']} ({igc['valid_fixes']} fixes, {igc['altitude_correction_note']}) | "
            f"launch AGL={igc['launch_agl_m']:+.2f} m, landing AGL={igc['landing_agl_m']:+.2f} m",
        ),
    ]

    width = max(len(k) for k, _ in rows)
    sep = "-" * 96
    print(sep)
    print("FREE FLIGHT LAB — PHASE 0 DEMO SUMMARY (all simulated performance values are ESTIMATES)")
    print(sep)
    for k, v in rows:
        print(f"  {k:<{width}} : {v}")
    print(sep)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Free Flight Lab Phase 0 Runnable Demo")
    parser.add_argument(
        "--out",
        type=Path,
        default=Path("build/demo"),
        help="Output directory for CSV, JSONL, PNG plots, and demo_summary.json",
    )
    args = parser.parse_args(argv)
    summary = run_demo(out_dir=args.out)
    _print_summary_table(summary)
    return 0 if summary["replay_verification"]["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
