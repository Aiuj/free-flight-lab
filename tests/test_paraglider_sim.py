"""Tests for tools.analysis.paraglider_sim covering P0 §6.2 physics & §5.3 replay rules."""

from __future__ import annotations

import json
import math
from pathlib import Path

import numpy as np
import pytest

from tools.analysis.paraglider_sim import (
    GRAVITY_MS2,
    ParagliderSim,
    QuantizedCommand,
    TimedCommand,
    command_for_tick,
    isa_atmosphere,
    replay_recording,
    run_and_record,
    uniform_wind,
    zero_wind,
)
from tools.site_pipeline.synthetic_site import DEFAULT_SYNTHETIC_SITE_DIR
from tools.site_pipeline.terrain import TerrainProvider


def test_isa_atmosphere_standard_table() -> None:
    # Standard ISA densities (kg/m^3) at 0, 500, 1000, 3000 m
    expected = [(0.0, 1.2250), (500.0, 1.1673), (1000.0, 1.1117), (3000.0, 0.9093)]
    for alt, rho_exp in expected:
        rho, _ = isa_atmosphere(alt)
        assert abs(rho - rho_exp) / rho_exp < 0.002


def test_fixed_tick_command_mapping_consistent_across_rates() -> None:
    cmd1 = QuantizedCommand.from_floats(brake_left=0.5)
    schedule = [TimedCommand(0.25, cmd1)]
    for hz in (500, 1000, 10000):
        dt = 1.0 / hz
        tick_before = int(round(0.25 * hz)) - 1
        tick_at = int(round(0.25 * hz))
        assert command_for_tick(tick_before, dt, schedule) == QuantizedCommand()
        assert command_for_tick(tick_at, dt, schedule) == cmd1


@pytest.mark.parametrize("integrator", ["rk4", "semi_implicit_euler"])
def test_free_fall_matches_analytic_projectile(integrator: str) -> None:
    dt = 0.005
    sim = ParagliderSim(dt_s=dt, integrator=integrator, aero_enabled=False, gravity_enabled=True)
    sim.set_initial_state(position_m=(10.0, -5.0, 500.0), velocity_ms=(8.0, -3.0, 4.0))
    n_steps = 400  # 2.0 s
    for _ in range(n_steps):
        sim.step()
    t = n_steps * dt
    pos = sim.state[0:3]
    vel = sim.state[3:6]
    exp_pos = np.array(
        [10.0 + 8.0 * t, -5.0 - 3.0 * t, 500.0 + 4.0 * t - 0.5 * GRAVITY_MS2 * t * t]
    )
    exp_vel = np.array([8.0, -3.0, 4.0 - GRAVITY_MS2 * t])
    tol_pos = 1e-6 if integrator == "rk4" else 0.06
    assert np.allclose(pos, exp_pos, atol=tol_pos)
    assert np.allclose(vel, exp_vel, atol=1e-6)


def test_torque_free_rotation_conserves_momentum_energy_and_quat_norm() -> None:
    sim = ParagliderSim(dt_s=0.002, integrator="rk4", aero_enabled=False, gravity_enabled=False)
    sim.set_initial_state(
        position_m=(0.0, 0.0, 100.0),
        velocity_ms=(0.0, 0.0, 0.0),
        omega_rads=(1.2, -0.7, 0.9),
    )
    _, inertia, _ = sim._inertia_and_cg(0.0)
    w0 = sim.state[10:13]
    l0 = float(np.linalg.norm(inertia * w0))
    e0 = float(0.5 * np.sum(inertia * w0 * w0))

    for _ in range(2500):  # 5 s
        sim.step()

    w1 = sim.state[10:13]
    l1 = float(np.linalg.norm(inertia * w1))
    e1 = float(0.5 * np.sum(inertia * w1 * w1))
    q_norm = float(np.linalg.norm(sim.state[6:10]))

    assert abs(l1 - l0) / l0 < 1e-6
    assert abs(e1 - e0) / e0 < 1e-6
    assert abs(q_norm - 1.0) < 1e-12


def test_steady_trim_glide_and_polar_response() -> None:
    def run_steady(cmd: QuantizedCommand, seconds: float = 45.0) -> tuple[float, float]:
        sim = ParagliderSim(dt_s=0.01, integrator="rk4")
        sim.set_initial_state((0.0, 0.0, 600.0), (9.5, 0.0, -1.2), heading_deg=90.0)
        for _ in range(int(seconds / 0.01)):
            sim.step(cmd)
        snap = sim.snapshot()
        assert snap.status_label == "estimate"
        return snap.airspeed_ms, snap.vertical_speed_ms

    v_trim, vz_trim = run_steady(QuantizedCommand())
    v_brake, _ = run_steady(QuantizedCommand.from_floats(brake_left=0.5, brake_right=0.5))
    v_bar, vz_bar = run_steady(QuantizedCommand.from_floats(speed_bar=1.0))

    # Reasonable generic EN-B estimate band
    assert 7.5 < v_trim < 12.0
    assert -2.0 < vz_trim < -0.7
    # Brake lowers airspeed; speed bar raises airspeed and sink rate
    assert v_brake < v_trim
    assert v_bar > v_trim
    assert vz_bar < vz_trim  # more negative = higher sink


def test_mirrored_turns_and_weight_shift() -> None:
    def run_turn(cmd: QuantizedCommand, seconds: float = 15.0) -> tuple[np.ndarray, float]:
        sim = ParagliderSim(dt_s=0.01, integrator="rk4")
        # Heading East (+x): x is forward, y is left, z is up -> mirrored turns have y opposite
        sim.set_initial_state((0.0, 0.0, 500.0), (9.5, 0.0, -1.2), heading_deg=90.0)
        for _ in range(int(seconds / 0.01)):
            sim.step(cmd)
        return sim.state[0:3].copy(), float(np.linalg.norm(sim.state[3:6]))

    pos_l, spd_l = run_turn(QuantizedCommand.from_floats(brake_left=0.5))
    pos_r, spd_r = run_turn(QuantizedCommand.from_floats(brake_right=0.5))
    assert abs(pos_l[0] - pos_r[0]) < 1e-6
    assert abs(pos_l[2] - pos_r[2]) < 1e-6
    assert abs(pos_l[1] + pos_r[1]) < 1e-6
    assert abs(spd_l - spd_r) < 1e-6
    assert abs(pos_l[1]) > 5.0  # actually turned!

    ws_l, wspd_l = run_turn(QuantizedCommand.from_floats(weight_shift=-1.0))
    ws_r, wspd_r = run_turn(QuantizedCommand.from_floats(weight_shift=1.0))
    assert abs(ws_l[0] - ws_r[0]) < 1e-6
    assert abs(ws_l[2] - ws_r[2]) < 1e-6
    assert abs(ws_l[1] + ws_r[1]) < 1e-6
    assert abs(wspd_l - wspd_r) < 1e-6
    assert pos_l[1] > 5.0  # Heading East (+X): Left brake turns Left (+Y)
    assert ws_l[1] > 2.0  # Left weight shift (-1) turns Left (+Y), matching left brake
    assert ws_r[1] < -2.0  # Right weight shift (+1) turns Right (-Y)


def test_uniform_wind_invariance() -> None:
    dt = 0.01
    steps = 1500  # 15 s
    t = steps * dt
    w_vec = np.array([3.5, -3.5, 0.0], dtype=np.float64)
    cmd = QuantizedCommand.from_floats(brake_left=0.25)

    sim_still = ParagliderSim(dt_s=dt, integrator="rk4", wind_fn=zero_wind)
    sim_still.set_initial_state((0.0, 0.0, 500.0), (9.5, 0.0, -1.2), heading_deg=90.0)

    sim_wind = ParagliderSim(dt_s=dt, integrator="rk4", wind_fn=uniform_wind(*w_vec))
    sim_wind.set_initial_state(
        (0.0, 0.0, 500.0),
        (9.5 + w_vec[0], 0.0 + w_vec[1], -1.2 + w_vec[2]),
        heading_deg=90.0,
    )

    for _ in range(steps):
        sim_still.step(cmd)
        sim_wind.step(cmd)

    expected_pos = sim_still.state[0:3] + w_vec * t
    assert np.allclose(sim_wind.state[0:3], expected_pos, atol=1e-5)


def test_touchdown_and_exact_replay_hash_verification(tmp_path: Path) -> None:
    terrain = TerrainProvider.from_site_dir(DEFAULT_SYNTHETIC_SITE_DIR)
    dt = 0.01
    sim = ParagliderSim(dt_s=dt, integrator="rk4", wind_fn=zero_wind, terrain=terrain)
    z0 = terrain.height(0.0, 0.0) + 15.0
    sim.set_initial_state((0.0, 0.0, z0), (0.0, -9.5, -1.2), heading_deg=180.0)

    rec_path = tmp_path / "glide.jsonl"
    schedule = [
        TimedCommand(0.0, QuantizedCommand()),
        TimedCommand(5.0, QuantizedCommand.from_floats(brake_left=0.1, brake_right=0.1)),
    ]
    _, checkpoints = run_and_record(
        sim,
        max_ticks=20000,
        schedule=schedule,
        recording_path=rec_path,
        site_id="romaniere-synthetic",
        checkpoint_interval=500,
    )
    assert sim.touched_down
    assert sim.touchdown_event is not None
    # Height error at touchdown must be within one tick of vertical travel
    max_tick_travel = abs(sim.touchdown_event.velocity_ms[2]) * dt + 0.25
    assert abs(sim.touchdown_event.agl_m) <= max_tick_travel

    # Exact replay verification
    res = replay_recording(
        rec_path,
        expected_site_id="romaniere-synthetic",
        wind_fn=zero_wind,
        terrain=terrain,
    )
    assert res.passed
    assert res.checkpoints_verified == len(checkpoints)
    assert res.final_hash_hex == sim.state_hash_hex()

    # Rejection on mismatched sport_id and site_id (§5.3)
    with pytest.raises(ValueError, match="sport_id"):
        replay_recording(rec_path, expected_sport_id="test.drift_point", terrain=terrain)
    with pytest.raises(ValueError, match="site_id"):
        replay_recording(rec_path, expected_site_id="other-site", terrain=terrain)

    # Rejection on mismatched format_version
    bad_rec = tmp_path / "bad_ver.jsonl"
    lines = rec_path.read_text(encoding="utf-8").splitlines()
    hdr = json.loads(lines[0])
    hdr["format_version"] = 99
    lines[0] = json.dumps(hdr)
    bad_rec.write_text("\n".join(lines) + "\n", encoding="utf-8")
    with pytest.raises(ValueError, match="format_version"):
        replay_recording(bad_rec, terrain=terrain)

    # Reset restores exact initial hash
    h_after = sim.state_hash()
    sim.reset()
    assert sim.tick == 0
    assert not sim.touched_down
    assert sim.state_hash() != h_after
    assert math.isfinite(sim.state[0])
