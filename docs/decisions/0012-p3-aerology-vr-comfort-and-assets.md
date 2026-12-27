# ADR-0012: C API v0.5.0, VR Anti-Nausea Comfort, and Photorealistic Asset Pipeline

| Field | Value |
|---|---|
| Status | Accepted (2026-12-21) |
| Stage | P2 follow-up / P3 start |
| Scope | `libwindsim/capi` v0.5.0, `WindSimUE` VR rendering & comfort, `/Game/Assets/` drop-in override pipeline |
| Review date | At P3 exit review |

## Context

1. **C API v0.5.0 & P3 aerology (`994906a`):** `SyntheticSoaringWind` gained deterministic gusts, wind-direction shifts, diurnal insolation, thermal surface layer, and turbulence/rotor zones (`ws_session_query_turbulence`), while `ParagliderSport` added canopy surge and asymmetric collapse telemetry (`collapse_left`, `collapse_right`, `canopy_surge_rad`, `turbulence_intensity`, `turbulence_zone`).
2. **VR nausea reported by owner:** Investigation found six contributing factors in `WindSimUE`:
   - Software `t.MaxFPS = 72/90` fighting OpenXR compositor frame pacing.
   - `r.AntiAliasingMethod=2` (TAA) causing temporal smear/shimmer on high-contrast ortho terrain.
   - Standard post-process `VignetteIntensity` being too weak (and disabled in 90 Hz) to block peripheral optical flow.
   - A sudden 40 cm vertical eye-height drop (`165 → 125 cm`) between `1 m` and `5 m` AGL right after takeoff in seated VR mode.
   - Weak cockpit rest frame / flat vertex-colored procedural materials and hidden 3D foliage.
3. **Photorealistic assets:** Procedural `UProceduralMeshComponent` pilot/harness and cone/ellipsoid foliage look polygonal. UE 5.8.4 already includes `ControlRig`, `IKRig`, `Fab`, and `MetaHuman` plugins.

## Decision

1. **Keep `libwindsim` C API v0.5.0 append-only and strictly deterministic** (all new aerology/gust parameters derive from `t = tick × dt` and remain marked *estimate* until validated against site tracks).
2. **VR anti-nausea stack (purely visual, zero simulation impact):**
   - Never cap `t.MaxFPS` in VR profiles (`t.MaxFPS = 0.0f` so OpenXR paces frames cleanly).
   - Enable **Forward Shading (`r.ForwardShading=True`) + 4x MSAA (`r.AntiAliasingMethod=3`, `r.MSAACount=4`)** in `DefaultEngine.ini` while keeping Lumen GI, Lumen Reflections, Ray Tracing, and `vr.InstancedStereo` disabled.
   - Generate a true peripheral post-process blinders material (`M_VrComfortTunnel`) driven dynamically by angular turn rate and vertical acceleration, with selectable `EWindSimComfortTunnelMode` (`Off`, `Light`, `Medium`, `Strong`; default `Medium` in 72 Hz, `Light` in 90 Hz).
   - Keep seated VR eye height constant across takeoff (`ComputeHarnessOffsetCm(..., bSeatedVrMode=true)`).
3. **Photorealistic asset drop-in architecture:**
   - Enable built-in UE 5.8 `ControlRig`, `IKRig`, and `Fab` plugins in `WindSimUE.uproject`.
   - Upgrade procedural PBR materials (`M_ParagliderFabric`, `M_HarnessFabric`) with micro-weave roughness/albedo noise so fallbacks look textured out of the box.
   - Automatically mount optional user-imported photorealistic assets from `/Game/Assets/Pilot/SK_Pilot`, `/Game/Assets/Equipment/SM_Harness{Pod,Open}`, and `/Game/Assets/Foliage/SM_{Pine,Oak,Garrigue,Rock}` (un-hiding HISM foliage layers automatically when photorealistic meshes are present).

## Consequences

- Clean checkouts and headless CI remain 100% self-contained with zero external asset downloads.
- Dropping a MetaHuman pilot and Quixel Megascans Provence trees/rocks into `/Game/Assets/` upgrades the visuals immediately with no C++ changes.
- VR comfort in headset still requires live owner verification on Quest 3 over Link (`AGENTS.md §6`).
