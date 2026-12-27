"""Deterministic Python 6-DOF rigid-body paraglider prototype (P0 §5.1, §5.3, §5.5, §7).

Conventions:
- World frame: local site ENU (x east, y north, z up), metres.
- Body frame: aerospace FRD (x forward, y right, z down), metres.
- Wind: air velocity vector in world frame (m/s).
- Time: fixed uint64 tick index; t = tick * dt (never accumulated float).
- Commands: quantized to 1/10,000 integer units before stepping & recording.
- State hash: 64-bit FNV-1a over canonical little-endian state serialization.
- All aerodynamic performance outputs are explicitly labelled `estimate`.
"""

from __future__ import annotations

import json
import math
import struct
from collections.abc import Callable
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any

import numpy as np

from tools.site_pipeline.terrain import TerrainProvider

GRAVITY_MS2 = 9.80665
FNV1A_64_OFFSET_BASIS = 0xCBF29CE484222325
FNV1A_64_PRIME = 0x100000001B3
UINT64_MASK = 0xFFFFFFFFFFFFFFFF

# Constant rotation mapping aerospace NED -> world ENU (det = +1)
_R_NED_TO_ENU = np.array(
    [
        [0.0, 1.0, 0.0],
        [1.0, 0.0, 0.0],
        [0.0, 0.0, -1.0],
    ],
    dtype=np.float64,
)

WindFunc = Callable[[np.ndarray, float], np.ndarray]


def isa_atmosphere(altitude_m: float, temp_offset_c: float = 0.0) -> tuple[float, float]:
    """ISA air density (kg/m^3) and temperature (K) at orthometric altitude (C4).

    Standard troposphere model (valid up to 11,000 m):
      T0 = 288.15 K, p0 = 101325 Pa, L = 0.0065 K/m, R = 287.05287 J/(kg*K).
    """
    t0 = 288.15
    p0 = 101325.0
    lapse = 0.0065
    r_air = 287.05287
    h = max(-500.0, min(altitude_m, 11000.0))
    t_isa = t0 - lapse * h
    p = p0 * (t_isa / t0) ** (GRAVITY_MS2 / (r_air * lapse))
    t_actual = t_isa + temp_offset_c
    rho = p / (r_air * t_actual)
    return rho, t_actual


def zero_wind(_pos_w: np.ndarray, _t: float) -> np.ndarray:
    return np.zeros(3, dtype=np.float64)


def uniform_wind(u_ms: float, v_ms: float, w_ms: float = 0.0) -> WindFunc:
    vec = np.array([u_ms, v_ms, w_ms], dtype=np.float64)

    def _fn(_pos_w: np.ndarray, _t: float) -> np.ndarray:
        return vec

    return _fn


# --- Quaternion helpers (w, x, y, z) representing body (FRD) -> world (ENU) ---


def quat_normalize(q: np.ndarray) -> np.ndarray:
    n = float(np.linalg.norm(q))
    if n < 1e-15:
        return np.array([1.0, 0.0, 0.0, 0.0], dtype=np.float64)
    return q / n


def quat_mul(q1: np.ndarray, q2: np.ndarray) -> np.ndarray:
    w1, x1, y1, z1 = q1
    w2, x2, y2, z2 = q2
    return np.array(
        [
            w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2,
            w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2,
            w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2,
            w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2,
        ],
        dtype=np.float64,
    )


def quat_to_rotmat(q: np.ndarray) -> np.ndarray:
    """Rotation matrix R (3x3) mapping body-frame vectors to world-frame vectors."""
    w, x, y, z = q
    return np.array(
        [
            [1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - w * z), 2.0 * (x * z + w * y)],
            [2.0 * (x * y + w * z), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - w * x)],
            [2.0 * (x * z - w * y), 2.0 * (y * z + w * x), 1.0 - 2.0 * (x * x + y * y)],
        ],
        dtype=np.float64,
    )


def rotmat_to_quat(r: np.ndarray) -> np.ndarray:
    """Convert proper 3x3 rotation matrix to unit quaternion (w, x, y, z)."""
    tr = r[0, 0] + r[1, 1] + r[2, 2]
    if tr > 0.0:
        s = 2.0 * math.sqrt(tr + 1.0)
        w = 0.25 * s
        x = (r[2, 1] - r[1, 2]) / s
        y = (r[0, 2] - r[2, 0]) / s
        z = (r[1, 0] - r[0, 1]) / s
    elif r[0, 0] > r[1, 1] and r[0, 0] > r[2, 2]:
        s = 2.0 * math.sqrt(1.0 + r[0, 0] - r[1, 1] - r[2, 2])
        w = (r[2, 1] - r[1, 2]) / s
        x = 0.25 * s
        y = (r[0, 1] + r[1, 0]) / s
        z = (r[0, 2] + r[2, 0]) / s
    elif r[1, 1] > r[2, 2]:
        s = 2.0 * math.sqrt(1.0 + r[1, 1] - r[0, 0] - r[2, 2])
        w = (r[0, 2] - r[2, 0]) / s
        x = (r[0, 1] + r[1, 0]) / s
        y = 0.25 * s
        z = (r[1, 2] + r[2, 1]) / s
    else:
        s = 2.0 * math.sqrt(1.0 + r[2, 2] - r[0, 0] - r[1, 1])
        w = (r[1, 0] - r[0, 1]) / s
        x = (r[0, 2] + r[2, 0]) / s
        y = (r[1, 2] + r[2, 1]) / s
        z = 0.25 * s
    return quat_normalize(np.array([w, x, y, z], dtype=np.float64))


def attitude_from_heading_pitch_roll(
    heading_deg: float, pitch_deg: float = 0.0, roll_deg: float = 0.0
) -> np.ndarray:
    """Build body(FRD)->world(ENU) quaternion from compass heading (0=N, 90=E), pitch, roll."""
    psi = math.radians(heading_deg)
    theta = math.radians(pitch_deg)
    phi = math.radians(roll_deg)

    cp, sp = math.cos(psi), math.sin(psi)
    ct, st = math.cos(theta), math.sin(theta)
    cr, sr = math.cos(phi), math.sin(phi)

    # Aerospace ZYX: R_body_to_ned = Rz(psi) @ Ry(theta) @ Rx(phi)
    r_b2ned = np.array(
        [
            [cp * ct, cp * st * sr - sp * cr, cp * st * cr + sp * sr],
            [sp * ct, sp * st * sr + cp * cr, sp * st * cr - cp * sr],
            [-st, ct * sr, ct * cr],
        ],
        dtype=np.float64,
    )
    r_b2enu = _R_NED_TO_ENU @ r_b2ned
    return rotmat_to_quat(r_b2enu)


# --- Quantized commands (§5.5) ---


@dataclass(frozen=True)
class QuantizedCommand:
    """Paragliding command v0 quantized in 1/10,000 integer units."""

    brake_left_q: int = 0  # [0, 10000]
    brake_right_q: int = 0  # [0, 10000]
    weight_shift_q: int = 0  # [-10000, 10000]
    speed_bar_q: int = 0  # [0, 10000]

    @classmethod
    def from_floats(
        cls,
        brake_left: float = 0.0,
        brake_right: float = 0.0,
        weight_shift: float = 0.0,
        speed_bar: float = 0.0,
    ) -> QuantizedCommand:
        def q_unit(v: float, lo: float, hi: float) -> int:
            clamped = min(max(v, lo), hi)
            return int(round(clamped * 10000.0))

        return cls(
            brake_left_q=q_unit(brake_left, 0.0, 1.0),
            brake_right_q=q_unit(brake_right, 0.0, 1.0),
            weight_shift_q=q_unit(weight_shift, -1.0, 1.0),
            speed_bar_q=q_unit(speed_bar, 0.0, 1.0),
        )

    def to_array(self) -> np.ndarray:
        return np.array(
            [
                self.brake_left_q / 10000.0,
                self.brake_right_q / 10000.0,
                self.weight_shift_q / 10000.0,
                self.speed_bar_q / 10000.0,
            ],
            dtype=np.float64,
        )

    def to_dict(self) -> dict[str, int]:
        return {
            "brake_left_q": self.brake_left_q,
            "brake_right_q": self.brake_right_q,
            "weight_shift_q": self.weight_shift_q,
            "speed_bar_q": self.speed_bar_q,
        }

    @classmethod
    def from_dict(cls, d: dict[str, Any]) -> QuantizedCommand:
        return cls(
            brake_left_q=int(d["brake_left_q"]),
            brake_right_q=int(d["brake_right_q"]),
            weight_shift_q=int(d["weight_shift_q"]),
            speed_bar_q=int(d["speed_bar_q"]),
        )


@dataclass(frozen=True)
class TimedCommand:
    """Command applied from the first tick k where k * dt >= time_s (P0 B2)."""

    time_s: float
    command: QuantizedCommand


def command_for_tick(tick: int, dt_s: float, schedule: list[TimedCommand]) -> QuantizedCommand:
    """Resolve active command for tick `tick` using the exact B2 rule (k * dt >= t_cmd)."""
    t = tick * dt_s
    active = QuantizedCommand()
    for item in schedule:
        if t + 1e-12 >= item.time_s:
            active = item.command
        else:
            break
    return active


# --- Generic EN-B Wing Parameters (P0 D1, all performance values are estimates) ---


@dataclass(frozen=True)
class WingParameters:
    """Generic EN-B paraglider parameters (P0 D1; unvalidated estimates)."""

    wing_id: str = "generic-en-b-p0"
    parameter_status: str = "estimate"
    pilot_mass_kg: float = 85.0
    wing_mass_kg: float = 5.0
    projected_area_m2: float = 22.0
    projected_span_m: float = 9.4
    aspect_ratio: float = 4.02
    line_length_m: float = 7.2
    anhedral_deg: float = 12.0
    rigging_trim_deg: float = 4.2
    speed_bar_max_pitch_deg: float = 3.2
    weight_shift_max_m: float = 0.15
    # Aerodynamic coefficients (textbook ram-air wing estimates tuned for EN-B glide band)
    cl0: float = 0.22
    cl_alpha_per_rad: float = 3.20
    cl_brake: float = 0.42
    alpha_stall_deg: float = 16.5
    cd0_wing: float = 0.022
    oswald_e: float = 0.85
    cd_brake: float = 0.14
    cda_lines_m2: float = 0.14
    cda_pilot_m2: float = 0.42
    # Canopy chordwise/stabilo rotational damping estimates
    pitch_damping_nms: float = 22.0
    yaw_damping_nms: float = 18.0
    roll_damping_extra_nms: float = 12.0
    # Control smoothing (§7)
    control_tau_s: float = 0.2
    control_rate_limit: float = 2.5

    @property
    def total_mass_kg(self) -> float:
        return self.pilot_mass_kg + self.wing_mass_kg


@dataclass(frozen=True)
class TouchdownEvent:
    """Emitted when the paraglider touches terrain (P0 D5)."""

    tick: int
    time_s: float
    position_m: tuple[float, float, float]
    velocity_ms: tuple[float, float, float]
    terrain_height_m: float
    agl_m: float


@dataclass(frozen=True)
class ParagliderSnapshot:
    """Snapshot v0 (§5.5): common pose + paragliding telemetry payload."""

    tick: int
    time_s: float
    position_m: tuple[float, float, float]
    attitude_quat: tuple[float, float, float, float]
    velocity_ms: tuple[float, float, float]
    angular_velocity_rads: tuple[float, float, float]
    airspeed_ms: float
    alpha_deg: float
    sideslip_deg: float
    vertical_speed_ms: float
    smoothed_controls: tuple[float, float, float, float]
    local_wind_ms: tuple[float, float, float]
    touchdown: bool
    status_label: str = "estimate"


def fnv1a_64(data: bytes) -> int:
    """64-bit FNV-1a hash (P0 §5.3)."""
    h = FNV1A_64_OFFSET_BASIS
    for b in data:
        h ^= b
        h = (h * FNV1A_64_PRIME) & UINT64_MASK
    return h


class ParagliderSim:
    """Deterministic 6-DOF rigid-body paraglider simulation."""

    SPORT_ID = "paragliding"
    MODULE_VERSION = "0.1.0"
    COMMAND_SCHEMA_VERSION = 0

    def __init__(
        self,
        *,
        wing: WingParameters | None = None,
        dt_s: float = 0.005,
        integrator: str = "rk4",
        aero_enabled: bool = True,
        gravity_enabled: bool = True,
        temp_offset_c: float = 0.0,
        wind_fn: WindFunc = zero_wind,
        terrain: TerrainProvider | None = None,
    ) -> None:
        if integrator not in ("rk4", "semi_implicit_euler"):
            raise ValueError(f"Unsupported integrator: {integrator!r}")
        self.wing = wing or WingParameters()
        self.dt_s = float(dt_s)
        self.integrator = integrator
        self.aero_enabled = aero_enabled
        self.gravity_enabled = gravity_enabled
        self.temp_offset_c = float(temp_offset_c)
        self.wind_fn = wind_fn
        self.terrain = terrain

        self.tick: int = 0
        self.state = np.zeros(17, dtype=np.float64)
        self.state[6] = 1.0  # identity quaternion
        self.touched_down: bool = False
        self.touchdown_event: TouchdownEvent | None = None
        self._initial_state = self.state.copy()

    def set_initial_state(
        self,
        position_m: tuple[float, float, float],
        velocity_ms: tuple[float, float, float],
        heading_deg: float = 0.0,
        pitch_deg: float = 0.0,
        roll_deg: float = 0.0,
        omega_rads: tuple[float, float, float] = (0.0, 0.0, 0.0),
    ) -> None:
        q = attitude_from_heading_pitch_roll(heading_deg, pitch_deg, roll_deg)
        s = np.zeros(17, dtype=np.float64)
        s[0:3] = position_m
        s[3:6] = velocity_ms
        s[6:10] = q
        s[10:13] = omega_rads
        s[13:17] = 0.0
        self.state = s
        self._initial_state = s.copy()
        self.tick = 0
        self.touched_down = False
        self.touchdown_event = None

    def set_raw_initial_state(self, state_vec: np.ndarray) -> None:
        s = np.asarray(state_vec, dtype=np.float64).copy()
        if s.shape != (17,):
            raise ValueError(f"Expected 17-element state vector, got {s.shape}")
        s[6:10] = quat_normalize(s[6:10])
        self.state = s
        self._initial_state = s.copy()
        self.tick = 0
        self.touched_down = False
        self.touchdown_event = None

    def reset(self) -> None:
        self.state = self._initial_state.copy()
        self.tick = 0
        self.touched_down = False
        self.touchdown_event = None

    @property
    def time_s(self) -> float:
        return self.tick * self.dt_s

    def state_hash(self) -> int:
        """Compute canonical 64-bit FNV-1a hash of (tick, 17-float state, touchdown flag)."""
        payload = struct.pack("<Q17d?", self.tick, *self.state.tolist(), self.touched_down)
        return fnv1a_64(payload)

    def state_hash_hex(self) -> str:
        return f"{self.state_hash():016x}"

    def _inertia_and_cg(self, weight_shift: float) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """Compute composite CG in harness-ref frame and principal inertia diagonal (kg*m^2)."""
        w = self.wing
        m_tot = w.total_mass_kg
        y_pilot = weight_shift * w.weight_shift_max_m
        r_pilot_ref = np.array([0.0, y_pilot, 0.0], dtype=np.float64)
        r_canopy_ref = np.array([0.0, 0.0, -w.line_length_m], dtype=np.float64)
        r_cg = (w.pilot_mass_kg * r_pilot_ref + w.wing_mass_kg * r_canopy_ref) / m_tot

        # Approximate body-frame diagonal inertia tensor about CG
        dp = r_pilot_ref - r_cg
        dc = r_canopy_ref - r_cg
        # Canopy distributed along span b
        i_wing_xx = w.wing_mass_kg * (w.projected_span_m**2) / 12.0
        i_wing_yy = w.wing_mass_kg * 0.5
        i_wing_zz = w.wing_mass_kg * (w.projected_span_m**2) / 12.0

        ixx = (
            i_wing_xx
            + w.wing_mass_kg * (dc[1] ** 2 + dc[2] ** 2)
            + w.pilot_mass_kg * (dp[1] ** 2 + dp[2] ** 2)
            + 8.0
        )
        iyy = (
            i_wing_yy
            + w.wing_mass_kg * (dc[0] ** 2 + dc[2] ** 2)
            + w.pilot_mass_kg * (dp[0] ** 2 + dp[2] ** 2)
            + 8.0
        )
        izz = (
            i_wing_zz
            + w.wing_mass_kg * (dc[0] ** 2 + dc[1] ** 2)
            + w.pilot_mass_kg * (dp[0] ** 2 + dp[1] ** 2)
            + 6.0
        )
        return r_cg, np.array([ixx, iyy, izz], dtype=np.float64), r_pilot_ref

    def _forces_and_moments(
        self, s: np.ndarray, t: float
    ) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """Compute total world force (N), body moment about CG (N*m), and inertia diag."""
        w = self.wing
        pos = s[0:3]
        vel = s[3:6]
        q = quat_normalize(s[6:10])
        omega = s[10:13]
        brake_l, brake_r, weight_shift, speed_bar = s[13:17]

        r_b2w = quat_to_rotmat(q)
        r_w2b = r_b2w.T

        r_cg, inertia_diag, r_pilot_ref = self._inertia_and_cg(weight_shift)

        force_w = np.zeros(3, dtype=np.float64)
        moment_b = np.zeros(3, dtype=np.float64)

        if self.gravity_enabled:
            force_w[2] -= w.total_mass_kg * GRAVITY_MS2

        if not self.aero_enabled:
            return force_w, moment_b, inertia_diag

        rho, _ = isa_atmosphere(float(pos[2]), self.temp_offset_c)

        anh = math.radians(w.anhedral_deg)
        ca, sa = math.cos(anh), math.sin(anh)
        rigging = math.radians(w.rigging_trim_deg - speed_bar * w.speed_bar_max_pitch_deg)
        alpha_stall = math.radians(w.alpha_stall_deg)
        s_panel = 0.5 * w.projected_area_m2
        y_panel = 0.25 * w.projected_span_m
        # Slight upward arc offset at ±span/4
        z_panel = -w.line_length_m + 0.15

        # Two half-wing panels: left (sign=-1) and right (sign=+1)
        panels = (
            (-1.0, brake_l, np.array([0.0, -y_panel, z_panel], dtype=np.float64)),
            (+1.0, brake_r, np.array([0.0, +y_panel, z_panel], dtype=np.float64)),
        )

        force_b_aero = np.zeros(3, dtype=np.float64)

        for side_sign, brake, r_panel_ref in panels:
            r_arm = r_panel_ref - r_cg
            pos_panel_w = pos + r_b2w @ r_arm
            v_wind_w = self.wind_fn(pos_panel_w, t)
            v_air_b = r_w2b @ (vel - v_wind_w) + np.cross(omega, r_arm)
            speed = float(np.linalg.norm(v_air_b))
            if speed < 1e-4:
                continue

            # Panel upward normal tilted inward by anhedral
            e_n = np.array([0.0, -side_sign * sa, -ca], dtype=np.float64)
            v_fwd = float(v_air_b[0])
            # Air moving in -e_n direction strikes underside of panel -> positive AoA
            v_from_below = float(-np.dot(v_air_b, e_n))
            alpha = math.atan2(v_from_below, max(v_fwd, 0.5)) + rigging

            # Smooth lift curve with gentle post-stall rollover
            cl_lin = w.cl0 + w.cl_alpha_per_rad * alpha + w.cl_brake * brake
            if alpha > alpha_stall:
                excess = alpha - alpha_stall
                stall_factor = math.exp(-3.5 * excess * excess)
                cl = cl_lin * stall_factor + 0.55 * (1.0 - stall_factor) * math.sin(2.0 * alpha)
            else:
                cl = max(-0.8, cl_lin)

            cd = (
                w.cd0_wing
                + (cl * cl) / (math.pi * w.aspect_ratio * w.oswald_e)
                + w.cd_brake * (brake**1.5)
            )

            q_dyn = 0.5 * rho * speed * speed
            v_hat = v_air_b / speed
            # Drag opposes local airflow
            f_drag = -q_dyn * s_panel * cd * v_hat

            # Lift direction is e_n orthogonalized against v_hat
            lift_dir = e_n - float(np.dot(e_n, v_hat)) * v_hat
            lift_norm = float(np.linalg.norm(lift_dir))
            if lift_norm > 1e-6:
                lift_dir = lift_dir / lift_norm
            else:
                lift_dir = e_n
            f_lift = q_dyn * s_panel * cl * lift_dir

            f_panel = f_lift + f_drag
            force_b_aero += f_panel
            # Flexible risers: preserve pendulum roll from CG offset while computing canopy yaw
            # about wing centerline (avoids unphysical rigid-frame adverse yaw from wing drag * y_cg).
            m_panel = np.cross(r_arm, f_panel)
            moment_b[0] += m_panel[0]
            moment_b[1] += m_panel[1]
            moment_b[2] += r_panel_ref[0] * f_panel[1] - r_panel_ref[1] * f_panel[0]

        # Coordinated weight-shift yaw entry into the weighted side (estimate)
        if abs(weight_shift) > 1e-6:
            v_fwd = max(0.0, float((r_w2b @ vel)[0]))
            q_ref = 0.5 * rho * v_fwd * v_fwd
            moment_b[2] += weight_shift * q_ref * w.projected_area_m2 * 0.032

        # Lines drag at midpoint between pilot and canopy
        r_lines_arm = np.array([0.0, 0.0, -0.5 * w.line_length_m], dtype=np.float64) - r_cg
        pos_lines_w = pos + r_b2w @ r_lines_arm
        v_lines_b = r_w2b @ (vel - self.wind_fn(pos_lines_w, t)) + np.cross(omega, r_lines_arm)
        spd_lines = float(np.linalg.norm(v_lines_b))
        if spd_lines > 1e-4:
            f_lines = -0.5 * rho * w.cda_lines_m2 * spd_lines * v_lines_b
            force_b_aero += f_lines
            moment_b += np.cross(r_lines_arm, f_lines)

        # Pilot drag at pilot point
        r_pilot_arm = r_pilot_ref - r_cg
        pos_pilot_w = pos + r_b2w @ r_pilot_arm
        v_pilot_b = r_w2b @ (vel - self.wind_fn(pos_pilot_w, t)) + np.cross(omega, r_pilot_arm)
        spd_pilot = float(np.linalg.norm(v_pilot_b))
        if spd_pilot > 1e-4:
            f_pilot = -0.5 * rho * w.cda_pilot_m2 * spd_pilot * v_pilot_b
            force_b_aero += f_pilot
            moment_b += np.cross(r_pilot_arm, f_pilot)

        # Canopy chordwise pitch & stabilo yaw/roll aerodynamic damping
        moment_b[0] -= w.roll_damping_extra_nms * omega[0]
        moment_b[1] -= w.pitch_damping_nms * omega[1]
        moment_b[2] -= w.yaw_damping_nms * omega[2]

        force_w += r_b2w @ force_b_aero
        return force_w, moment_b, inertia_diag

    def _deriv(self, s: np.ndarray, t: float, cmd_target: np.ndarray) -> np.ndarray:
        """Compute time derivative ds/dt of the 17-element state vector."""
        w = self.wing
        vel = s[3:6]
        q = quat_normalize(s[6:10])
        omega = s[10:13]
        ctrl = s[13:17]

        force_w, moment_b, inertia = self._forces_and_moments(s, t)
        acc_w = force_w / w.total_mass_kg

        # Euler rigid-body rotation equations: I * d(omega)/dt = M - omega x (I * omega)
        i_omega = inertia * omega
        domega = (moment_b - np.cross(omega, i_omega)) / inertia

        # Quaternion kinematics: dq/dt = 0.5 * q ⊗ (0, omega)
        dq = 0.5 * quat_mul(q, np.array([0.0, omega[0], omega[1], omega[2]], dtype=np.float64))

        # First-order control smoothing with rate limit
        dctrl = np.clip(
            (cmd_target - ctrl) / w.control_tau_s,
            -w.control_rate_limit,
            w.control_rate_limit,
        )

        ds = np.empty(17, dtype=np.float64)
        ds[0:3] = vel
        ds[3:6] = acc_w
        ds[6:10] = dq
        ds[10:13] = domega
        ds[13:17] = dctrl
        return ds

    def step(self, command: QuantizedCommand | None = None) -> TouchdownEvent | None:
        """Advance simulation by one fixed tick."""
        if self.touched_down:
            return None

        cmd = command if command is not None else QuantizedCommand()
        cmd_target = cmd.to_array()
        t = self.tick * self.dt_s
        dt = self.dt_s

        if self.integrator == "rk4":
            s0 = self.state
            k1 = self._deriv(s0, t, cmd_target)
            k2 = self._deriv(s0 + 0.5 * dt * k1, t + 0.5 * dt, cmd_target)
            k3 = self._deriv(s0 + 0.5 * dt * k2, t + 0.5 * dt, cmd_target)
            k4 = self._deriv(s0 + dt * k3, t + dt, cmd_target)
            s_next = s0 + (dt / 6.0) * (k1 + 2.0 * k2 + 2.0 * k3 + k4)
            s_next[6:10] = quat_normalize(s_next[6:10])
        else:
            # Semi-implicit Euler: update velocities first, then positions & attitude
            ds = self._deriv(self.state, t, cmd_target)
            s_next = self.state.copy()
            s_next[3:6] += dt * ds[3:6]
            s_next[10:13] += dt * ds[10:13]
            s_next[0:3] += dt * s_next[3:6]
            q_new = self.state[6:10] + dt * 0.5 * quat_mul(
                self.state[6:10],
                np.array([0.0, s_next[10], s_next[11], s_next[12]], dtype=np.float64),
            )
            s_next[6:10] = quat_normalize(q_new)
            s_next[13:17] += dt * ds[13:17]

        # Clamp smoothed controls to valid bounds
        s_next[13] = min(max(s_next[13], 0.0), 1.0)
        s_next[14] = min(max(s_next[14], 0.0), 1.0)
        s_next[15] = min(max(s_next[15], -1.0), 1.0)
        s_next[16] = min(max(s_next[16], 0.0), 1.0)

        self.state = s_next
        self.tick += 1

        # Touchdown check against terrain (P0 D5)
        if self.terrain is not None:
            ts = self.terrain.sample(float(self.state[0]), float(self.state[1]))
            if ts.in_bounds and float(self.state[2]) <= ts.height_m:
                self.touched_down = True
                agl = float(self.state[2]) - ts.height_m
                evt = TouchdownEvent(
                    tick=self.tick,
                    time_s=self.time_s,
                    position_m=(float(self.state[0]), float(self.state[1]), float(self.state[2])),
                    velocity_ms=(float(self.state[3]), float(self.state[4]), float(self.state[5])),
                    terrain_height_m=ts.height_m,
                    agl_m=agl,
                )
                self.touchdown_event = evt
                return evt
        return None

    def snapshot(self) -> ParagliderSnapshot:
        """Capture Snapshot v0 (§5.5)."""
        pos = self.state[0:3]
        vel = self.state[3:6]
        q = self.state[6:10]
        omega = self.state[10:13]
        ctrl = self.state[13:17]
        t = self.time_s

        r_b2w = quat_to_rotmat(q)
        w_vec = self.wind_fn(pos, t)
        v_air_b = r_b2w.T @ (vel - w_vec)
        airspeed = float(np.linalg.norm(v_air_b))
        alpha_deg = math.degrees(math.atan2(float(v_air_b[2]), max(float(v_air_b[0]), 1e-6)))
        sideslip_deg = math.degrees(
            math.asin(min(max(float(v_air_b[1]) / max(airspeed, 1e-6), -1.0), 1.0))
        )

        return ParagliderSnapshot(
            tick=self.tick,
            time_s=t,
            position_m=(float(pos[0]), float(pos[1]), float(pos[2])),
            attitude_quat=(float(q[0]), float(q[1]), float(q[2]), float(q[3])),
            velocity_ms=(float(vel[0]), float(vel[1]), float(vel[2])),
            angular_velocity_rads=(float(omega[0]), float(omega[1]), float(omega[2])),
            airspeed_ms=airspeed,
            alpha_deg=alpha_deg,
            sideslip_deg=sideslip_deg,
            vertical_speed_ms=float(vel[2]),
            smoothed_controls=(float(ctrl[0]), float(ctrl[1]), float(ctrl[2]), float(ctrl[3])),
            local_wind_ms=(float(w_vec[0]), float(w_vec[1]), float(w_vec[2])),
            touchdown=self.touched_down,
        )


# --- JSONL Recording & Exact Replay Verification (P0 §5.3, B6) ---


@dataclass(frozen=True)
class ReplayResult:
    """Outcome of replaying a JSONL recording."""

    passed: bool
    checkpoints_verified: int
    final_tick: int
    final_hash_hex: str
    mismatches: tuple[str, ...] = ()


def run_and_record(
    sim: ParagliderSim,
    max_ticks: int,
    schedule: list[TimedCommand],
    recording_path: Path | str,
    *,
    site_id: str = "none",
    checkpoint_interval: int = 1000,
    trace_stride: int = 20,
) -> tuple[list[ParagliderSnapshot], dict[int, str]]:
    """Run `sim`, write JSONL recording v0, and return (sampled_snapshots, checkpoints)."""
    rec_path = Path(recording_path)
    rec_path.parent.mkdir(parents=True, exist_ok=True)

    header = {
        "type": "header",
        "format_version": 0,
        "sport_id": sim.SPORT_ID,
        "module_version": sim.MODULE_VERSION,
        "command_schema_version": sim.COMMAND_SCHEMA_VERSION,
        "site_id": site_id,
        "wing_id": sim.wing.wing_id,
        "dt_s": sim.dt_s,
        "integrator": sim.integrator,
        "aero_enabled": sim.aero_enabled,
        "gravity_enabled": sim.gravity_enabled,
        "temp_offset_c": sim.temp_offset_c,
        "initial_state": sim.state.tolist(),
    }

    lines: list[str] = [json.dumps(header, separators=(",", ":"))]
    snapshots: list[ParagliderSnapshot] = [sim.snapshot()]
    checkpoints: dict[int, str] = {}

    last_cmd: QuantizedCommand | None = None

    for _ in range(max_ticks):
        cmd = command_for_tick(sim.tick, sim.dt_s, schedule)
        if cmd != last_cmd:
            lines.append(
                json.dumps(
                    {"type": "cmd", "tick": sim.tick, "cmd": cmd.to_dict()},
                    separators=(",", ":"),
                )
            )
            last_cmd = cmd

        sim.step(cmd)

        if sim.tick % trace_stride == 0 or sim.touched_down:
            snapshots.append(sim.snapshot())

        if sim.tick % checkpoint_interval == 0:
            h = sim.state_hash_hex()
            checkpoints[sim.tick] = h
            lines.append(
                json.dumps(
                    {"type": "checkpoint", "tick": sim.tick, "state_hash": h},
                    separators=(",", ":"),
                )
            )

        if sim.touched_down:
            break

    # Final checkpoint
    if sim.tick not in checkpoints:
        h = sim.state_hash_hex()
        checkpoints[sim.tick] = h
        lines.append(
            json.dumps(
                {"type": "checkpoint", "tick": sim.tick, "state_hash": h},
                separators=(",", ":"),
            )
        )

    rec_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return snapshots, checkpoints


def replay_recording(
    recording_path: Path | str,
    *,
    expected_sport_id: str = ParagliderSim.SPORT_ID,
    expected_site_id: str | None = None,
    wing: WingParameters | None = None,
    wind_fn: WindFunc = zero_wind,
    terrain: TerrainProvider | None = None,
) -> ReplayResult:
    """Replay a JSONL recording v0 and verify every state-hash checkpoint."""
    rec_path = Path(recording_path)
    raw_lines = [ln for ln in rec_path.read_text(encoding="utf-8").splitlines() if ln.strip()]
    if not raw_lines:
        raise ValueError(f"Empty recording file: {rec_path}")

    header = json.loads(raw_lines[0])
    if header.get("type") != "header":
        raise ValueError("Recording line 1 must be a header record")
    if header.get("format_version") != 0:
        raise ValueError(
            f"Unsupported recording format_version: expected 0, found {header.get('format_version')}"
        )
    if header.get("sport_id") != expected_sport_id:
        raise ValueError(
            f"Recording sport_id mismatch: expected {expected_sport_id!r}, "
            f"found {header.get('sport_id')!r}"
        )
    if header.get("command_schema_version") != ParagliderSim.COMMAND_SCHEMA_VERSION:
        raise ValueError(
            f"Recording command_schema_version mismatch: expected "
            f"{ParagliderSim.COMMAND_SCHEMA_VERSION}, found {header.get('command_schema_version')}"
        )
    if expected_site_id is not None and header.get("site_id") != expected_site_id:
        raise ValueError(
            f"Recording site_id mismatch: expected {expected_site_id!r}, "
            f"found {header.get('site_id')!r}"
        )

    cmd_by_tick: dict[int, QuantizedCommand] = {}
    expected_checkpoints: dict[int, str] = {}
    max_tick = 0

    for ln in raw_lines[1:]:
        rec = json.loads(ln)
        rtype = rec.get("type")
        if rtype == "cmd":
            t_idx = int(rec["tick"])
            cmd_by_tick[t_idx] = QuantizedCommand.from_dict(rec["cmd"])
        elif rtype == "checkpoint":
            t_idx = int(rec["tick"])
            expected_checkpoints[t_idx] = str(rec["state_hash"])
            max_tick = max(max_tick, t_idx)

    sim = ParagliderSim(
        wing=wing or WingParameters(),
        dt_s=float(header["dt_s"]),
        integrator=str(header["integrator"]),
        aero_enabled=bool(header["aero_enabled"]),
        gravity_enabled=bool(header["gravity_enabled"]),
        temp_offset_c=float(header["temp_offset_c"]),
        wind_fn=wind_fn,
        terrain=terrain,
    )
    sim.set_raw_initial_state(np.array(header["initial_state"], dtype=np.float64))

    active_cmd = QuantizedCommand()
    mismatches: list[str] = []
    verified = 0

    for _ in range(max_tick):
        if sim.tick in cmd_by_tick:
            active_cmd = cmd_by_tick[sim.tick]
        sim.step(active_cmd)
        if sim.tick in expected_checkpoints:
            actual = sim.state_hash_hex()
            exp = expected_checkpoints[sim.tick]
            if actual != exp:
                mismatches.append(f"tick {sim.tick}: expected {exp}, got {actual}")
            verified += 1
        if sim.touched_down:
            break

    return ReplayResult(
        passed=(len(mismatches) == 0 and verified == len(expected_checkpoints)),
        checkpoints_verified=verified,
        final_tick=sim.tick,
        final_hash_hex=sim.state_hash_hex(),
        mismatches=tuple(mismatches),
    )


def snapshot_to_flat_dict(snap: ParagliderSnapshot) -> dict[str, Any]:
    """Convert snapshot to a flat CSV-friendly dictionary."""
    d = asdict(snap)
    return {
        "tick": d["tick"],
        "time_s": d["time_s"],
        "x_m": d["position_m"][0],
        "y_m": d["position_m"][1],
        "z_m": d["position_m"][2],
        "vx_ms": d["velocity_ms"][0],
        "vy_ms": d["velocity_ms"][1],
        "vz_ms": d["velocity_ms"][2],
        "airspeed_ms": d["airspeed_ms"],
        "alpha_deg": d["alpha_deg"],
        "sideslip_deg": d["sideslip_deg"],
        "vertical_speed_ms": d["vertical_speed_ms"],
        "wind_u_ms": d["local_wind_ms"][0],
        "wind_v_ms": d["local_wind_ms"][1],
        "wind_w_ms": d["local_wind_ms"][2],
        "touchdown": int(d["touchdown"]),
    }
