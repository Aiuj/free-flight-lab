# Simulation Conventions (P0-B1)

> Frozen reference for coordinate frames, units, wind direction, time, quantization, and text I/O across `libwindsim`, `tools/`, scenarios, and the Unreal Engine boundary. Authoritative source: [p0-prove-the-inputs.md §5.1](implementation/paragliding/p0-prove-the-inputs.md#51-conventions-b1) and [general-design.md §5.2](design/general-design.md#52-site-format).

| Field | Value |
|---|---|
| Version | 1.0 (P0-B1 frozen reference) |
| Status | Frozen for P0 (C, D, E, F workstreams code against this document) |
| Related ADR | [0003-site-frame-and-vertical-datum.md](decisions/0003-site-frame-and-vertical-datum.md) |

---

## 1. Units

- **SI units everywhere internally**:
  - Length / position: metres (`m`)
  - Time: seconds (`s`)
  - Mass: kilograms (`kg`)
  - Angle: radians (`rad`)
  - Velocity: metres per second (`m/s`)
  - Angular velocity: radians per second (`rad/s`)
  - Force: newtons (`N`)
  - Torque / moment: newton-metres (`N·m`)
  - Pressure: pascals (`Pa`)
  - Air density: kilograms per cubic metre (`kg/m³`)
  - Temperature: kelvin (`K`) in physics equations; Celsius (`°C`) allowed only in configuration/display fields explicitly named `*_c`
- **Boundary-only non-SI units**: Degrees (`*_deg`), kilometres per hour (`*_kmh`), and millimetres (`*_mm`) appear **only** at input/config/UI boundaries and must carry an explicit unit suffix in every JSON key and variable name (AGENTS.md §11).
- **Standard gravity**: $g_0 = 9.80665\ \text{m/s}^2$, constant in the local site frame, pointing along $(0, 0, -1)$ (downward).

---

## 2. World Frame (Local Site Frame — ENU)

All simulation physics, terrain queries, wind fields, and projected IGC tracks operate in a **right-handed local site frame**:

| Axis | Direction | Positive sense |
|---|---|---|
| $+x$ | **East** | Increasing longitude |
| $+y$ | **North** | Increasing latitude (grid north = true north at the site origin) |
| $+z$ | **Up** | Increasing orthometric elevation |

### 2.1 Horizontal Projection
- Local **Transverse Mercator** projection centred on the site origin $(\varphi_0, \lambda_0)$ on the GRS80 ellipsoid:
  ```text
  +proj=tmerc +lat_0=<lat_0_deg> +lon_0=<lon_0_deg> +k=1 +x_0=0 +y_0=0 +ellps=GRS80 +units=m +no_defs
  ```
- At the origin $(x, y) = (0, 0)$, grid north equals true north and scale factor $k = 1$.
- For French sites (La Romanière, Planfait), source IGN RGE ALTI tiles are in **RGF93 / Lambert-93 (`EPSG:2154`)** and resampled into this local Transverse Mercator frame with grid rows ordered **north-to-south** and a fixed **NW–SE** triangle diagonal for terrain interpolation.

### 2.2 Vertical Coordinate ($z$)
- **$z$ is orthometric height (altitude above mean sea level)** in the site's vertical datum — **NGF-IGN69 (`EPSG:5720`)** in France — **not** height above a local ellipsoid tangent plane.
- **Rationale**: A true tangent plane drops by $\Delta z \approx d^2 / (2 R_\oplus)$ — about $0.7\ \text{m}$ at $3\ \text{km}$ and $17.7\ \text{m}$ at $15\ \text{km}$, which would visibly distort distant ridges and lake surfaces at Planfait.
- Physics treats this $(x, y, z)$ frame as flat Euclidean space with uniform gravity $\vec{g} = (0, 0, -g_0)$.

### 2.3 Heading / Azimuth Convention
- Compass heading / bearing $\psi_{\text{compass}}$ in degrees (at input/display boundaries) follows standard aviation/navigation convention:
  - $0^\circ$ = North ($+y$)
  - $90^\circ$ = East ($+x$)
  - $180^\circ$ = South ($-y$)
  - $270^\circ$ = West ($-x$)
- Unit horizontal direction vector in world ENU for compass heading $\psi_{\text{compass}}$ (radians):
  $$\hat{h}_{\text{ENU}} = (\sin \psi_{\text{compass}},\ \cos \psi_{\text{compass}},\ 0)$$

---

## 3. Body Frame (Paraglider Aerospace FRD)

The paraglider rigid body uses the standard **right-handed aerospace FRD** frame fixed to the composite glider+pilot body:

| Axis | Direction | Positive sense |
|---|---|---|
| $+x_b$ | **Forward** | Along the canopy longitudinal axis (nose) |
| $+y_b$ | **Right** | Toward the right wingtip (starboard) |
| $+z_b$ | **Down** | Toward the pilot / nadir in level flight |

### 3.1 Attitude Quaternion & Frame Transforms
- Attitude is stored as a unit quaternion $q = (w, x, y, z)$ representing the rotation **from body FRD to world ENU**:
  $$\vec{v}_{\text{world}} = R(q)\, \vec{v}_{\text{body}}, \qquad \vec{v}_{\text{body}} = R(q)^T\, \vec{v}_{\text{world}}$$
- **Identity orientation alignment**:
  - When flying level due **North** ($\text{heading} = 0^\circ$, $\text{pitch} = 0$, $\text{roll} = 0$):
    - Body $+x_b$ (forward) aligns with World $+y$ (north)
    - Body $+y_b$ (right) aligns with World $+x$ (east)
    - Body $+z_b$ (down) aligns with World $-z$ (down)
  - The corresponding rotation matrix $R_{\text{FRD}\to\text{ENU}}(\text{heading}=0, \text{pitch}=0, \text{roll}=0)$ is:
    $$R_0 = \begin{bmatrix} 0 & 1 & 0 \\ 1 & 0 & 0 \\ 0 & 0 & -1 \end{bmatrix}, \quad \det(R_0) = +1$$
  - For general Euler angles — compass heading $\psi$ (clockwise from North), pitch $\theta$ (nose up positive), roll $\phi$ (right wing down positive):
    $$R_{\text{FRD}\to\text{ENU}}(\psi, \theta, \phi) = R_z(-\psi)\, R_0\, R_y(\theta)\, R_x(\phi)$$
    where $R_z(\alpha)$ rotates about $+z_{\text{world}}$ (counter-clockwise looking from above), and $R_y(\theta)$, $R_x(\phi)$ are standard right-handed rotations about body $+y_b$ and $+x_b$.
  - **Check**: At $\psi = 90^\circ$ (East), $\theta = 0, \phi = 0$: forward $+x_b \mapsto (1, 0, 0)$ (East), right $+y_b \mapsto (0, -1, 0)$ (South), down $+z_b \mapsto (0, 0, -1)$ (Down).
  - **Check**: Positive pitch $\theta > 0$ raises $+x_b$ toward $+z_{\text{world}}$ (nose up). Positive roll $\phi > 0$ lowers $+y_b$ toward $-z_{\text{world}}$ (right wing down).
- **Quaternion normalization**: Normalize $q \leftarrow q / \|q\|$ after every integration step and keep the canonical hemisphere ($w \ge 0$, or consistent sign continuity) documented in the integrator; state hashing hashes the stored normalized $(w, x, y, z)$ IEEE-754 little-endian doubles.

### 3.2 Aerodynamic Angles
- Air-relative velocity of a point (or panel) in body FRD:
  $$\vec{v}_{\text{air, body}} = R(q)^T \bigl(\vec{v}_{\text{point, world}} - \vec{w}_{\text{world}}\bigr) = (u_a, v_a, w_a)$$
- True airspeed: $V_a = \|\vec{v}_{\text{air, body}}\|$.
- Angle of attack ($\alpha$, positive when airflow comes from below the nose, i.e. $w_a > 0$):
  $$\alpha = \operatorname{atan2}(w_a, u_a)$$
- Sideslip angle ($\beta$, positive when airflow comes from the right, i.e. $v_a > 0$):
  $$\beta = \operatorname{asin}\!\left(\operatorname{clamp}\!\left(\frac{v_a}{\max(V_a, \epsilon)},\ -1,\ 1\right)\right)$$

---

## 4. Wind Convention

- **Internal storage and `WorldQuery::wind(pos, t)`**: Wind is always the **velocity vector of the moving air** in world ENU `(u, v, w)` in `m/s` — i.e., the direction the air blows **towards**:
  - $u$: eastward air velocity (`+u` = blowing toward East, i.e. a West wind)
  - $v$: northward air velocity (`+v` = blowing toward North, i.e. a South wind)
  - $w$: upward air velocity (`+w` = updraft / ridge lift, `-w` = downdraft / sink)
- **Meteorological "from" direction**: Used **only** in scenario files (`from_deg`), site manifests, and UI display.
- **Conversion from meteorological `(from_deg, speed_ms)` to world ENU velocity**:
  Let $\theta_{\text{from}} = \text{from\_deg} \cdot \frac{\pi}{180}$:
  $$u = -\text{speed\_ms} \cdot \sin(\theta_{\text{from}}), \qquad v = -\text{speed\_ms} \cdot \cos(\theta_{\text{from}}), \qquad w = 0$$
  - **Examples**:
    - Wind **from North** (`from_deg = 0`, `speed_ms = 5`): $(u, v, w) = (0, -5, 0)$ (air moves South).
    - Wind **from West** (`from_deg = 270`, `speed_ms = 5`): $(u, v, w) = (+5, 0, 0)$ (air moves East).
    - Wind **from South-West** (`from_deg = 225`, `speed_ms = 5`): $(u, v, w) = (+3.536, +3.536, 0)$ (air moves North-East).
- **Inverse conversion** (for display, when horizontal speed $V_h = \sqrt{u^2 + v^2} > 0$):
  $$\text{from\_deg} = \bigl(\operatorname{atan2}(-u, -v) \cdot \tfrac{180}{\pi} + 360\bigr) \bmod 360$$

---

## 5. Unreal Engine Boundary (P1+)

Unreal Engine 5 uses **centimetres** and a **left-handed** coordinate system. All conversions happen strictly at the `WindSimUE` boundary — `libwindsim` never knows about Unreal coordinates.

| Unreal axis | Formula from World ENU (`m`) | Direction |
|---|---|---|
| $X_{\text{UE}}$ | $+100 \cdot x$ | East (`cm`) |
| $Y_{\text{UE}}$ | $-100 \cdot y$ | South (`cm`) |
| $Z_{\text{UE}}$ | $+100 \cdot z$ | Up (`cm`) |

- This is the **East–South–Up (ESU)** convention used by Cesium for Unreal.
- **Inverse**: $x = 0.01 \cdot X_{\text{UE}}$, $y = -0.01 \cdot Y_{\text{UE}}$, $z = 0.01 \cdot Z_{\text{UE}}$.
- **Handedness**: Reflection across the $y$-axis flips handedness from right-handed ENU to left-handed ESU; orientation quaternions and angular velocities must apply the corresponding similarity transform at the Unreal adapter boundary.
- **Large-world origin rebasing** is handled exclusively inside `WindSimUE`.

---

## 6. Time and Fixed-Tick Scheduling

- **Tick index**: `uint64_t` (`Tick`), starting at `0` at session creation/reset.
- **Tick duration**: Fixed constant `dt = 1.0 / tick_rate_hz` (exact double computed once at session creation; default candidates in P0: `500 Hz`, `1000 Hz`, `10000 Hz`).
- **Simulation time**: Always computed directly from the tick index:
  $$t = \text{static\_cast<double>}(\text{tick}) \times dt$$
  **Never** accumulate `t += dt` across ticks (prevents floating-point drift).
- **Timed control mapping (B2 rule)**: A scripted control event specified at time $t_{\text{cmd}} \ge 0$ applies starting at the first tick $k$ such that:
  $$k \cdot dt \ge t_{\text{cmd}} \quad \Longleftrightarrow \quad k = \lceil t_{\text{cmd}} / dt \rceil$$
  computed deterministically (e.g. using exact integer/tolerant ceiling so `t_cmd = 10.0` at `dt = 0.001` maps to `k = 10000`, never `10001` due to binary float representation: `k = floor(t_cmd * tick_rate_hz + 1e-9)` when `t_cmd * tick_rate_hz` is within `1e-9` of an integer, otherwise `ceil(t_cmd * tick_rate_hz)`).
- **Host rendering loop**: Advances simulation in whole ticks only, with bounded catch-up per render frame; overruns are reported, never masked by changing `dt`.

---

## 7. Command Quantization

All continuous pilot commands are quantized to signed/unsigned integers **before** entering the simulation step and **before** recording, guaranteeing bit-exact replay across JSONL recordings and live runs.

### Paragliding Command Schema v0
- **Quantization scale**: $Q = 10{,}000$ ($1\ \text{unit} = 10^{-4}$ of full travel).

| Field | Physical range | Clamped & quantized integer (`int32`) | Dequantized float (`double`) |
|---|---|---|---|
| `brake_left` | $[0.0,\ 1.0]$ | $\operatorname{round}(\operatorname{clamp}(v, 0, 1) \cdot 10000) \in [0,\ 10000]$ | $q / 10000.0$ |
| `brake_right` | $[0.0,\ 1.0]$ | $\operatorname{round}(\operatorname{clamp}(v, 0, 1) \cdot 10000) \in [0,\ 10000]$ | $q / 10000.0$ |
| `weight_shift` | $[-1.0,\ +1.0]$ | $\operatorname{round}(\operatorname{clamp}(v, -1, 1) \cdot 10000) \in [-10000,\ +10000]$ | $q / 10000.0$ |
| `speed_bar` | $[0.0,\ 1.0]$ | $\operatorname{round}(\operatorname{clamp}(v, 0, 1) \cdot 10000) \in [0,\ 10000]$ | $q / 10000.0$ |

- Rounding uses round-half-away-from-zero (`std::llround` / Python half-away-from-zero equivalent) after clamping to the valid range.

---

## 8. Text Files, Locale, and Determinism

- **Encoding**: UTF-8 without BOM for all source code, JSON, JSONL, CSV, and Markdown files.
- **Line endings**: LF (`\n`) in committed code, JSON, and Markdown (configured via `.gitattributes`).
- **Invariant culture**: Because the workstation locale is `fr-FR`, **all** numeric formatting and parsing in C++, Python, and PowerShell MUST use invariant culture (`.` decimal separator, no thousands separator). Never rely on default locale formatting or parse localized console output (AGENTS.md §2).
- **Floating-point flags (C++)**: `/fp:precise` and explicit FMA contraction setting identical across all CMake presets (`win-debug`, `win-release`, `win-release-core`).
- **Canonical binary serialization**: Little-endian IEEE-754 `double` / `float` and two's-complement fixed-width integers (`uint64_t`, `int32_t`, `uint16_t`). Normalize `-0.0` to `+0.0` before hashing.
