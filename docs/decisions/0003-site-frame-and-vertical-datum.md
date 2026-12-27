# ADR-0003: Site Frame and Vertical Datum Handling

| Field | Value |
|---|---|
| Status | Accepted (P0) |
| Date | 2026-12-19 |
| Task | P0-B1, P0-E2 |
| References | [p0-prove-the-inputs.md §5.1](../implementation/paragliding/p0-prove-the-inputs.md#51-conventions-b1), [conventions.md](../conventions.md) |

---

## Context

The simulator combines georeferenced French DEMs (IGN RGE ALTI 1 m in RGF93 / Lambert-93 `EPSG:2154` with NGF-IGN69 orthometric heights `EPSG:5720`), IGC GPS/barometric flight tracks (WGS84 lat/lon + pressure/GNSS altitudes), WindNinja 3D wind meshes, rigid-body flight physics, and Unreal Engine rendering.

Two coordinate choices are costly to reverse once terrain tiles, wind grids, and tracks are built:
1. Whether to use a local ellipsoid tangent plane (ECEF-to-ENU) or a projected horizontal frame with orthometric height `z`.
2. How to handle grid orientation and vertical elevation precision in 16-bit heightmap tiles.

## Decision

1. **Horizontal frame**: Use a **local Transverse Mercator (`tmerc`) projection** centred on each site's origin $(\varphi_0, \lambda_0)$ on the GRS80 ellipsoid:
   ```text
   +proj=tmerc +lat_0=<lat_0_deg> +lon_0=<lon_0_deg> +k=1 +x_0=0 +y_0=0 +ellps=GRS80 +units=m +no_defs
   ```
   - Axes are right-handed **ENU**: `+x` East, `+y` North, `+z` Up, in metres.
   - Grid north equals true north at the origin, avoiding Lambert-93 meridian convergence skew across the site.
2. **Vertical coordinate (`z`)**: Use **orthometric height** directly in the site's official vertical datum (**NGF-IGN69 / `EPSG:5720`** in France), **not** height above a flat ellipsoid tangent plane.
   - A tangent plane drops by $d^2 / (2 R_\oplus)$ ($\approx 0.7\ \text{m}$ at 3 km and $\approx 17.7\ \text{m}$ at 15 km), which would distort lake level and distant ridges at Planfait (30 × 30 km).
   - Physics treats $(x, y, z)$ as a flat Cartesian frame with constant downward gravity $g_0 = 9.80665\ \text{m/s}^2$.
3. **16-bit terrain heightmap quantization**:
   - Store heights as `uint16` with per-site `height_scale_m` and `height_offset_m` in `manifest.json`:
     $$z = \text{height\_offset\_m} + \text{raw\_u16} \times \text{height\_scale\_m}$$
   - La Romanière uses `height_scale_m = 0.01` m (range 0–655.35 m); Planfait will use `~0.05` m (range 0–3,276.75 m).
   - Fixed grid row order **north-to-south** and fixed **NW–SE** triangle diagonal so C++, Python, and Unreal (P1) share identical ground contact heights.
4. **IGC altitude separation**:
   - Keep pressure altitude (ISA 1013.25 hPa) and GNSS altitude (ellipsoid vs geoid — ~50 m separation in Provence) as **separate channels** and apply documented per-flight/per-device corrections when projecting into the site frame.

## Consequences

- **Positive**:
  - Horizontal round-trip accuracy (`WGS84 / EPSG:2154 ↔ local tmerc`) is well under `0.1 m` across 30 × 30 km site domains.
  - Orthometric heights match IGN RGE ALTI, aviation charts, and FFVL/Syride launch & landing elevations without curvature drop-off.
  - Clean separation from Unreal's left-handed centimetre ESU frame (`X = +100x, Y = -100y, Z = +100z`).
- **Negative**:
  - Minor scale distortion away from the central meridian ($< 10^{-5}$ at 15 km), negligible for paragliding flight physics.
  - Cross-border or global sites outside France must declare their local vertical datum in `manifest.json`.
