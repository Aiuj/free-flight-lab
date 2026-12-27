# ADR-0011: P2 Synthetic Training Wind Fields, C API v0.4.0 and Pilot Eye Placement

| Field | Value |
|---|---|
| Status | Accepted (P2), pending owner and pilot validation of the values |
| Date | 2026-12-20 |
| Tasks | P2-D4E (engineering follow-ups to owner feedback on P2-D4) |
| References | [ADR-0009](0009-p2-launch-inflation-and-capi-v03.md), [ADR-0010](0010-p2-vr-comfort-input-and-tracking-loss.md), [exit-report.md](../reports/p2/exit-report.md), [general-design.md §4.4, §5](../design/general-design.md) |

---

## Context

After the first owner flights the P2 build was changed to start on a training field instead of the 6 m/s WindNinja case (`2b21eb9`, `03779b7`). That work added a wind class, `SoaringWind`, whose breeze direction, thermal position, launch altitude and strengths were constants in `libwindsim/world`, exposed through a new C API wind type `romaniere_soaring` without a version change. The Unreal adapter also repeated the practice wind vector and its label as literals.

The same work stabilized the harness pivot that carries the camera, hands and wing, and placed the eye 165 cm above the simulated point (the pilot's feet on the ground). That offset was set in the pawn frame, so in a 45° bank the eye moved about 1.2 m sideways around the simulated point while the horizon stayed level.

## Decision

1. **Generic, parameterized field.** `SyntheticSoaringWind` in `libwindsim/world` takes a `SyntheticSoaringParams` struct: breeze direction, mean speed and sinusoidal variation; slope lift from a terrain gradient over an upwind and downwind baseline; one Gaussian thermal with a centre, reference altitude, radius, cycling strength, downwind drift and decay height. No site value remains in the library.
2. **Site values live in the scenario.** The JSON wind type is `synthetic_soaring`, named like `synthetic_ridge`. `from_deg` and `speed_ms` are required. The other values default to neutral or generic values (no thermal unless given). `scenarios/romaniere-p2-soaring.json` carries the La Romanière values. The cycle periods are 52.36 s and 69.81 s, decimal values that survive JSON round trips exactly.
3. **C API v0.4.0.** Accepting a new wind type in scenarios and `ws_session_set_wind` is an additive feature, so the minor version goes from 3 to 4. No struct or function changed. Hosts that check only the major version are unaffected.
4. **One source for training winds in Unreal.** For ground starts, the adapter reads the `wind` object of the practice and soaring scenarios for live wind switches and derives the practice HUD label from it. The WindNinja case and the airborne uniform case keep the P1 equal-speed pair.
5. **Eye placement.** The harness pivot offset is world up expressed in the pawn frame (`AWindSimFlightPawn::ComputeHarnessOffsetCm`), so the eye stays straight above the simulated point in any attitude. It is 165 cm standing on the ground and 125 cm seated in flight, blended with a smoothstep between 1 m and 5 m AGL. Both heights are estimates.

## Consequences

- All values are training estimates (design §4.4). They do not establish site accuracy for P3, and the HUD and scenario description say "synthetic".
- Below its reference altitude the thermal keeps full strength down to the ground. There is no surface layer. Pilots may judge this unrealistic; it is a parameter question for P3.
- The reference flight is unchanged to within 1 mm at 60 s (283.804 m MSL, +32.6 m above launch). The state hash changed because the thermal and breeze cycles are now given as periods.
- The eye blend moves the view 40 cm vertically over a few seconds after liftoff and before touchdown. The owner should judge whether this is comfortable in the headset.
- CTest now flies the practice and soaring scenarios and checks replay and reset (`test_p2_training_scenarios`). The test is skipped when the local IGN terrain is absent (P0-X6).
