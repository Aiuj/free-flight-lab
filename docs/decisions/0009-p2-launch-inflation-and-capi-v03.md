# ADR-0009: P2 Simplified Launch, Inflation & Ground Handling Model and C API v0.3.0

| Field | Value |
|---|---|
| Status | Accepted (P2) |
| Date | 2026-12-20 |
| Tasks | P2-B1, P2-B2, P2-B3, P2-C3 |
| References | [p2-launch-and-pcvr.md](../implementation/paragliding/p2-launch-and-pcvr.md), [general-design.md §3.2, §7.1, §9 P2](../design/general-design.md), [ADR-0001](0001-simulation-rate-and-integrator.md), [ADR-0002](0002-recording-format-and-state-hash.md) |

---

## Context

Stage P1 started flights airborne near the Barres Rouges ridge (`WS_FLIGHT_AIRBORNE`) and ended on ground contact (`WS_FLIGHT_TOUCHDOWN`). Stage P2 requires a complete, repeatable **ground launch → ridge passes → landing → restart** loop on both desktop and Quest 3 PCVR at La Romanière–Barres Rouges while strictly preserving:
- The §3.2 dependency rule (`core` and `world` never include sport or Unreal headers; Unreal interacts only through `windsim.h`),
- 1,000 Hz deterministic fixed-tick simulation with `/fp:precise` and canonical replay hashing,
- Backwards compatibility with P1 scenarios, v0 command payloads, and `win-release-core` (sport-free build).

## Options Considered

1. **Multi-body / multi-cell cloth inflation simulation from the start**
   - High physics complexity, heavy tuning burden without independent ground-handling telemetry, and significant risk of violating P2's 90 Hz VR budget and schedule before pilot feedback is even gathered.
2. **Unreal-side scripted animation that teleports into airborne flight**
   - Violates AGENTS.md §10 (physics never reads Unreal state; Unreal only reads snapshots) and breaks headless CTest/CLI replay determinism.
3. **Deterministic state-machine inflation & ground-handling model inside `libwindsim/sports/paragliding` + backwards-compatible C API v0.3.0 (chosen)**
   - Models `ground_ready -> inflating -> ground_handling -> airborne -> landed` (and `inflation_aborted` recovery) deterministically inside the paragliding sport module at 1,000 Hz using `world` terrain queries (`HeightmapTerrain`) and local wind.
   - Keeps `core` and `world` completely sport-agnostic; Unreal drives visual canopy/line animation purely from read-only snapshot/telemetry fields.

## Decision

Adopt **Option 3** with C API version **`0.3.0`** (`WINDSIM_API_VERSION_MINOR = 3U`):

1. **Flight state enum (`ws_flight_state_t`, backwards-compatible values):**
   - `WS_FLIGHT_AIRBORNE = 0`
   - `WS_FLIGHT_TOUCHDOWN = 1` (aliased as `WS_FLIGHT_LANDED = 1`)
   - `WS_FLIGHT_GROUND_READY = 2`
   - `WS_FLIGHT_INFLATING = 3`
   - `WS_FLIGHT_GROUND_HANDLING = 4`
   - Lifecycle events: `inflation_started`, `canopy_overhead`, `inflation_aborted`, `liftoff`, `touchdown`.
2. **Versioned command payload (`ws_paragliding_command_v1_t`, 28 bytes via `ws_paragliding_command_v1_pack`):**
   - Retains `brake_left [0,1]`, `brake_right [0,1]`, `weight_shift [-1,1]`, `speed_bar [0,1]`.
   - Adds `riser_a [0,1]`, `run_throttle [-1,1]`, `ground_yaw_rate [-1,1]` for inflation, ground handling, and foot-launch run.
   - Legacy v0 16-byte payloads (`ws_paragliding_command_pack`) remain accepted by `ws_session_step` and auto-upgraded with zero ground inputs so all P1 tests and replays stay compatible.
3. **Append-only telemetry & snapshot v1 fields:**
   - Adds `headwind_ms`, `crosswind_ms` (wind projections along instantaneous heading, resolving P1 wind instrumentation ambiguity),
   - Adds `inflation_progress [0,1]`, `canopy_pitch_rad` (`-π/2` behind pilot on ground → `0` overhead), `canopy_roll_rad`, `applied_riser_a`, `applied_run_throttle`, and `ground_contact` so Unreal can render canopy/line states and drive controller haptics without coupling back into physics.
4. **Ground launch scenario mode:**
   - Scenarios specifying `"start_mode": "ground_launch"` snap initial Z to `HeightmapTerrain` elevation at the launch patch (e.g. Launch 1875 `(0, 0)` = `251.16 m`, slope `19.8°`) with zero initial velocity in `WS_FLIGHT_GROUND_READY`.
   - Reference P2 scenarios (`p2/sim-launch` @ `23c0618`): `scenarios/romaniere-p2-launch-to-landing.json` (real Barres Rouges + WindNinja `180° @ 6 m/s`) and `scenarios/romaniere-p2-launch-synthetic.json` (CI synthetic fixture).
   - Airborne scenarios continue to seed initial ground velocity as `v_ground = v_air + local_wind(pos_0, 0)` (fixing the P1 spawn bug).

## Consequences

- **Positive**: 100% deterministic launch-to-landing replays in CLI, CTest, and Unreal; zero sport leakage into `core`/`world`; backwards-compatible with P1 v0 commands and `win-release-core`; clean visual hooks for Unreal canopy/line rendering.
- **Negative**: Simplified inflation does not model asymmetric frontal collapses or tangled lines on launch; these remain scoped to later stages (P7 incidents) if pilot validation justifies the complexity.

## Review Date

Review after P2 pilot validation (P2-D4) alongside brake-release and turn-recovery feedback to decide whether higher-DOF canopy/pilot coupling is needed in P3.
