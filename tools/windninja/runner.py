"""WindNinja 4.0.0 CLI wrapper (P0 F1)."""

from __future__ import annotations

import os
import shutil
import subprocess
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class WindNinjaConfig:
    """Configuration for a single WindNinja 4.0.0 mass-and-momentum CLI solve."""

    elevation_file: Path
    output_dir: Path
    input_speed_ms: float
    input_direction_from_deg: float
    mesh_resolution_m: float = 50.0
    num_threads: int = 8
    momentum_flag: bool = True
    number_of_iterations: int = 300
    write_vtk_output: bool = True
    write_ascii_output: bool = True
    output_wind_height_m: float = 20.0
    vegetation: str = "grass"


DEFAULT_WINDNINJA_SEARCH_PATHS: tuple[Path, ...] = (
    Path(r"C:\WindNinja\WindNinja-4.0.0\bin\WindNinja_cli.exe"),
    Path(r"C:\Program Files\WindNinja\WindNinja-4.0.0\bin\WindNinja_cli.exe"),
)


def find_windninja_cli(explicit_path: Path | str | None = None) -> Path | None:
    """Prefer explicit and environment overrides, then PATH and Windows defaults."""
    if explicit_path is None:
        explicit_path = os.environ.get("WINDSIM_WINDNINJA_CLI") or None
    if explicit_path is not None:
        p = Path(explicit_path)
        return p if p.is_file() else None
    found = shutil.which("WindNinja_cli") or shutil.which("WindNinja_cli.exe")
    if found:
        return Path(found)
    for candidate in DEFAULT_WINDNINJA_SEARCH_PATHS:
        if candidate.is_file():
            return candidate
    return None


def render_windninja_cfg(cfg: WindNinjaConfig) -> str:
    """Render a WindNinja `.cfg` file with invariant-culture decimal points."""
    lines = [
        f"num_threads = {cfg.num_threads}",
        f"elevation_file = {cfg.elevation_file}",
        "initialization_method = domainAverageInitialization",
        "time_zone = UTC",
        f"input_speed = {cfg.input_speed_ms:.3f}",
        "input_speed_units = mps",
        "output_speed_units = mps",
        f"input_direction = {cfg.input_direction_from_deg:.2f}",
        "input_wind_height = 10.0",
        "units_input_wind_height = m",
        f"output_wind_height = {cfg.output_wind_height_m:.2f}",
        "units_output_wind_height = m",
        f"vegetation = {cfg.vegetation}",
        f"mesh_resolution = {cfg.mesh_resolution_m:.2f}",
        "units_mesh_resolution = m",
        f"momentum_flag = {'true' if cfg.momentum_flag else 'false'}",
        f"number_of_iterations = {cfg.number_of_iterations}",
        f"write_vtk_output = {'true' if cfg.write_vtk_output else 'false'}",
        f"write_ascii_output = {'true' if cfg.write_ascii_output else 'false'}",
        f"output_path = {cfg.output_dir}",
    ]
    return "\n".join(lines) + "\n"


def write_windninja_cfg(cfg: WindNinjaConfig, cfg_path: Path | str) -> Path:
    """Write a WindNinja `.cfg` file to disk."""
    out = Path(cfg_path)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(render_windninja_cfg(cfg), encoding="utf-8")
    return out


def run_windninja(
    cfg: WindNinjaConfig,
    *,
    cli_path: Path | str | None = None,
    timeout_s: float = 1800.0,
) -> subprocess.CompletedProcess[str]:
    """Run WindNinja 4.0.0 CLI with the given configuration.

    Raises FileNotFoundError with setup instructions if WindNinja is not yet installed (X7).
    """
    exe = find_windninja_cli(cli_path)
    if exe is None:
        raise FileNotFoundError(
            "WindNinja_cli.exe not found (prerequisite X7). "
            "Check WINDSIM_WINDNINJA_CLI or install WindNinja 4.0.0 per docs/setup/local-setup.md §2.6, "
            "or use tools.windninja.synthetic_ridge for the P0 F5 synthetic ridge baseline."
        )
    cfg.output_dir.mkdir(parents=True, exist_ok=True)
    cfg_file = write_windninja_cfg(cfg, cfg.output_dir / "windninja_run.cfg")
    return subprocess.run(
        [str(exe), str(cfg_file)],
        capture_output=True,
        text=True,
        timeout=timeout_s,
        check=True,
    )
