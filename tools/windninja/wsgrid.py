"""Gridded terrain-following wind field (.wsgrid v0) reader/writer and trilinear sampler (P0 C3, §5.6)."""

from __future__ import annotations

import json
import math
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np

from tools.site_pipeline.terrain import TerrainProvider, sha256_file

DEFAULT_AGL_LEVELS_M: tuple[float, ...] = (
    5.0,
    10.0,
    20.0,
    30.0,
    50.0,
    75.0,
    100.0,
    150.0,
    200.0,
    300.0,
    500.0,
    800.0,
)


@dataclass(frozen=True)
class WsGridMetadata:
    """JSON sidecar metadata for a .wsgrid v0 file."""

    schema_version: int
    case_id: str
    from_deg: float
    speed_ms: float
    ref_height_agl_m: float
    stability: str
    generator: str  # e.g. "synthetic" or "WindNinja 4.0.0 momentum"
    generator_version: str
    x_min: float
    y_min: float
    dx: float
    dy: float
    nx: int
    ny: int
    agl_levels_m: tuple[float, ...]
    units: str = "m/s"
    axes: str = "x east, y north, z up"
    note: str = ""

    def to_dict(self, binary_file: str, binary_sha256: str) -> dict[str, Any]:
        return {
            "schema_version": self.schema_version,
            "case_id": self.case_id,
            "from_deg": self.from_deg,
            "speed_ms": self.speed_ms,
            "ref_height_agl_m": self.ref_height_agl_m,
            "stability": self.stability,
            "generator": self.generator,
            "generator_version": self.generator_version,
            "units": self.units,
            "axes": self.axes,
            "grid": {
                "x_min": self.x_min,
                "y_min": self.y_min,
                "dx": self.dx,
                "dy": self.dy,
                "nx": self.nx,
                "ny": self.ny,
                "agl_levels_m": list(self.agl_levels_m),
            },
            "binary_file": binary_file,
            "binary_sha256": binary_sha256,
            "note": self.note,
        }

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> WsGridMetadata:
        if data.get("schema_version") != 0:
            raise ValueError(f"Unsupported .wsgrid schema_version: {data.get('schema_version')}")
        g = data["grid"]
        return cls(
            schema_version=0,
            case_id=str(data["case_id"]),
            from_deg=float(data["from_deg"]),
            speed_ms=float(data["speed_ms"]),
            ref_height_agl_m=float(data["ref_height_agl_m"]),
            stability=str(data.get("stability", "neutral")),
            generator=str(data["generator"]),
            generator_version=str(data.get("generator_version", "")),
            x_min=float(g["x_min"]),
            y_min=float(g["y_min"]),
            dx=float(g["dx"]),
            dy=float(g["dy"]),
            nx=int(g["nx"]),
            ny=int(g["ny"]),
            agl_levels_m=tuple(float(v) for v in g["agl_levels_m"]),
            units=str(data.get("units", "m/s")),
            axes=str(data.get("axes", "x east, y north, z up")),
            note=str(data.get("note", "")),
        )


class WsGrid:
    """Terrain-following 3D wind grid with trilinear interpolation in (x, y, agl)."""

    def __init__(self, metadata: WsGridMetadata, vectors: np.ndarray) -> None:
        nz = len(metadata.agl_levels_m)
        expected_shape = (nz, metadata.ny, metadata.nx, 3)
        arr = np.asarray(vectors, dtype="<f4")
        if arr.shape != expected_shape:
            raise ValueError(f"Expected wind array shape {expected_shape}, got {arr.shape}")
        self.metadata = metadata
        self.vectors = arr  # (nz, ny, nx, 3) float32 little-endian: (u, v, w)
        self._agl = np.asarray(metadata.agl_levels_m, dtype=np.float64)

    @property
    def x_max(self) -> float:
        return self.metadata.x_min + self.metadata.dx * (self.metadata.nx - 1)

    @property
    def y_max(self) -> float:
        return self.metadata.y_min + self.metadata.dy * (self.metadata.ny - 1)

    def save(self, wsgrid_path: Path | str) -> tuple[Path, Path]:
        """Write binary `<path>.wsgrid` and JSON sidecar `<path>.wsgrid.json`."""
        bin_path = Path(wsgrid_path)
        if bin_path.suffix != ".wsgrid":
            bin_path = bin_path.with_suffix(".wsgrid")
        bin_path.parent.mkdir(parents=True, exist_ok=True)
        sidecar_path = bin_path.with_suffix(".wsgrid.json")

        self.vectors.astype("<f4", copy=False).tofile(bin_path)
        digest = sha256_file(bin_path)
        sidecar_data = self.metadata.to_dict(binary_file=bin_path.name, binary_sha256=digest)
        sidecar_path.write_text(json.dumps(sidecar_data, indent=2) + "\n", encoding="utf-8")
        return bin_path, sidecar_path

    @classmethod
    def load(cls, path: Path | str, verify_checksum: bool = True) -> WsGrid:
        """Load a .wsgrid v0 pair from either the `.wsgrid` or `.wsgrid.json` path."""
        p = Path(path)
        if p.name.endswith(".wsgrid.json"):
            sidecar_path = p
            data = json.loads(sidecar_path.read_text(encoding="utf-8"))
            bin_path = sidecar_path.parent / data["binary_file"]
        else:
            bin_path = p
            sidecar_path = bin_path.with_suffix(".wsgrid.json")
            data = json.loads(sidecar_path.read_text(encoding="utf-8"))

        if verify_checksum and "binary_sha256" in data:
            actual = sha256_file(bin_path)
            if actual != data["binary_sha256"]:
                raise ValueError(
                    f"Checksum mismatch for {bin_path}: expected {data['binary_sha256']}, got {actual}"
                )

        meta = WsGridMetadata.from_dict(data)
        nz = len(meta.agl_levels_m)
        raw = np.fromfile(bin_path, dtype="<f4")
        expected = nz * meta.ny * meta.nx * 3
        if raw.size != expected:
            raise ValueError(
                f"Wind binary size mismatch: expected {expected} float32, got {raw.size}"
            )
        return cls(meta, raw.reshape((nz, meta.ny, meta.nx, 3)))

    def sample_agl(self, x: float, y: float, agl_m: float) -> tuple[float, float, float]:
        """Trilinearly interpolate air velocity (u, v, w) at (x, y, height_agl_m)."""
        m = self.metadata
        fx = (x - m.x_min) / m.dx
        fy = (y - m.y_min) / m.dy

        fx = min(max(fx, 0.0), float(m.nx - 1))
        fy = min(max(fy, 0.0), float(m.ny - 1))

        ix0 = min(int(math.floor(fx)), m.nx - 2)
        iy0 = min(int(math.floor(fy)), m.ny - 2)
        tx = fx - ix0
        ty = fy - iy0

        # Vertical level bracket in AGL
        agl = min(max(agl_m, float(self._agl[0])), float(self._agl[-1]))
        iz1 = int(np.searchsorted(self._agl, agl, side="right"))
        iz1 = min(max(iz1, 1), len(self._agl) - 1)
        iz0 = iz1 - 1
        z0 = float(self._agl[iz0])
        z1 = float(self._agl[iz1])
        tz = 0.0 if z1 == z0 else (agl - z0) / (z1 - z0)

        v = self.vectors
        c000 = v[iz0, iy0, ix0]
        c100 = v[iz0, iy0, ix0 + 1]
        c010 = v[iz0, iy0 + 1, ix0]
        c110 = v[iz0, iy0 + 1, ix0 + 1]
        c001 = v[iz1, iy0, ix0]
        c101 = v[iz1, iy0, ix0 + 1]
        c011 = v[iz1, iy0 + 1, ix0]
        c111 = v[iz1, iy0 + 1, ix0 + 1]

        c00 = c000 * (1.0 - tx) + c100 * tx
        c10 = c010 * (1.0 - tx) + c110 * tx
        c01 = c001 * (1.0 - tx) + c101 * tx
        c11 = c011 * (1.0 - tx) + c111 * tx

        c0 = c00 * (1.0 - ty) + c10 * ty
        c1 = c01 * (1.0 - ty) + c11 * ty

        res = c0 * (1.0 - tz) + c1 * tz
        return (float(res[0]), float(res[1]), float(res[2]))

    def sample(
        self, x: float, y: float, z: float, terrain: TerrainProvider
    ) -> tuple[float, float, float]:
        """Sample air velocity (u, v, w) at world position (x, y, z) above `terrain`."""
        ts = terrain.sample(x, y)
        agl = max(0.0, z - ts.height_m) if ts.in_bounds else max(0.0, z)
        return self.sample_agl(x, y, agl)
