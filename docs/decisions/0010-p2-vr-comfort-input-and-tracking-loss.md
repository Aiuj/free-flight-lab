# ADR-0010: P2 Quest 3 VR Input Mapping, Tracking-Loss Safety, Comfort Options & Quality Profiles

| Field | Value |
|---|---|
| Status | Accepted (P2) |
| Date | 2026-12-20 |
| Tasks | P2-C1, P2-C2, P2-C3, P2-C4 |
| References | [p2-launch-and-pcvr.md](../implementation/paragliding/p2-launch-and-pcvr.md), [general-design.md §3.1, §7.1–7.3, §8, §9 P2](../design/general-design.md), [AGENTS.md §6, §10](../../AGENTS.md) |

---

## Context

Stage P2 extends `WindSimUE` (UE 5.8.4, OpenXR on Meta Quest 3 via Link) from P1's airborne ridge flight into a full **ground launch → ridge passes → landing → restart** loop. Paragliding in PCVR introduces specific human-factors and safety hazards:
- Pilots constantly look left, right, up at the canopy, and down at the landing field; head rotation must **never** steer the wing.
- Quest 3 inside-out controller tracking can drop when hands reach high (virtual toggles/risers) or near the harness; sudden input jumps or stale full-brake holds can induce violent spins or nausea.
- Seated/standing posture varies across testers, and motion sickness sensitivity requires selectable comfort aids and separate **72 Hz ("VR comfort")** vs **90 Hz ("VR quality")** profiles without Lumen or ray tracing.

## Decision

Implement the following VR control, safety, comfort, and profile contract in `unreal/WindSimUE/` (`p2/ue-vr` @ `4561b7c`), decoupled from `libwindsim` (Unreal sends only quantized commands via `windsim.h` v0.3.0 and reads snapshots):

1. **Free-look isolation:**
   - `ComputeMappedControlsP2` and `ComputeHeadsetLeanWeightShift` never read HMD yaw or pitch. Looking around with the headset never steers or rolls the wing, whether optional headset lean is disabled or enabled.
2. **Controller tracking-loss guard (`ApplyTrackingLossGuard`):**
   - Monitors left and right controller tracking validity independently.
   - Holds last valid input across a **`0.25 s`** transient glitch grace window.
   - On sustained tracking loss, smoothly ramps affected inputs toward safe hands-up trim (**`0.10`** brake, **`0.0`** weight shift and speed bar) at **`0.65 / s`** with zero violent snap.
   - On tracking re-acquisition, smoothly blends back to live controller input over **`0.35 s`**.
   - Displays a high-contrast **`TRACKING LOST (L/R/L+R) - SAFE HOLD`** warning banner on both the VR Stereo Flight Deck and the 2D HUD, and zeroes haptic output on any untracked hand.
3. **Recentering (`[V]` / Quest 3 Left `Y`):**
   - Resets OpenXR orientation and position using `View` tracking origin (seated mode) or `LocalFloor` (standing mode), captures the neutral HMD lean reference and hands-up virtual toggle reference Z, and resets desktop free-look without perturbing simulation state.
4. **Brakes, haptics, weight shift & launch controls:**
   - **Brakes:** Supports triggers, grips, and virtual toggle downward pull (`55 cm` travel below calibrated hands-up Z) with progressive controller haptic feedback (`SetHapticsByValue`) scaling with brake travel and airspeed pressure.
   - **Weight shift:** Thumbstick baseline plus opt-in calibrated headset lateral lean (`[L]`).
   - **Ground launch:** A-riser inflation (`[I]` / Dual Grips), ground run (`[Space]` / `Up` / Stick-Fwd), ground steering (`[Arrows]` / Stick X), Start Mode toggle (`[N]`, Ground Launch ↔ Airborne Ridge), Wind toggle (`[W]` / Right `A`), Restart (`[R]` / Right `B`).
5. **Comfort options & explicit quality profiles:**
   - Runtime toggles: dynamic vignette (`[G]`), optional stabilized horizon (`[K]`), seated/standing mode (`[B]`).
   - Explicit profiles (`[P]` / CLI `-WindSimProfile=VrComfort72Hz|VrQuality90Hz|FlatScreen`), all strictly preserving VR rendering constraints: `r.DynamicGlobalIlluminationMethod=0` (no Lumen), `r.ReflectionMethod=0`, `r.RayTracing=0`, `vr.InstancedStereo=0`.
6. **Visual canopy & lines decoupled from physics:**
   - `UWindSimCanopyComponent::UpdateVisualState` animates canopy tilt, arch, thickness, and suspension lines across `PreLaunch -> Inflating -> GroundHandling -> LaunchRun -> Airborne -> Landed` purely from `ws_telemetry_t` (`flight_state`, `inflation_progress`, `canopy_pitch_rad`, `canopy_roll_rad`, applied brakes). Automated tests confirm zero replay-hash drift.
7. **Amendment, 2026-12-23 (owner request):** VR is no longer first-person only. Right Thumbstick Click now switches between the pilot view and a chase view with a level horizon, bounded turn rate and an instant cut. The quality profile keeps `[P]` and the CLI option. See [flight-handling.md](../setup/flight-handling.md#chase-view-and-flight-aids-2026-12-23).
8. **Amendment, 2026-12-23 (owner request):** Right `B` no longer restarts and Right `A` no longer changes the wind. Right `B` opens the flight menu, which holds take-off, main menu, settings and quit. Rows that end the flight need a second press. The keyboard is unchanged. See [flight-handling.md](../setup/flight-handling.md#flight-menu-in-the-headset-2026-12-23).
9. **Amendment, 2026-12-23 (owner request):** Holding Right `A` in flight folds the big ears. In the chase view the right stick turns the camera around the glider (at most 60 deg/s, level horizon, included in the comfort tunnel) and no longer drives weight shift or speed bar. See [flight-handling.md](../setup/flight-handling.md#pilot-bank-ears-by-hand-and-chase-orbit-2026-12-23). A short press now keeps the ears folded ([ADR-0028](0028-map-first-menus-and-latched-ears.md)).

## Consequences

- **Positive**: Deterministic, unit-tested VR input and safety logic (`WindSim.P2.VrFreeLookIsolation`, `VrRecenterAndComfortProfiles`, `VrTrackingLossFallback`, `VrVirtualToggleAndHaptics`, `CanopyStatesAndReplayHashInvariance`); comfortable fallback on inside-out occlusion; explicit 72 Hz vs 90 Hz profiling switches.
- **Negative**: Virtual toggle travel (`55 cm`), glitch grace (`0.25 s`), and comfort vignette intensity are initial engineering defaults whose ergonomics can only be validated by humans in the headset (tracked as `pending evidence` in [owner-validation-checklist.md](../reports/p2/owner-validation-checklist.md)).

## Review Date

Review after P2 owner and 2–3 pilot Quest 3 validation sessions (P2-D4) to tune tracking-loss ramp rates, haptic curves, and comfort defaults before P3.
