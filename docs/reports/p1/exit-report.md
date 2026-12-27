# P1 exit report — La Romanière

**Closed by owner approval on 2026-12-20.** The owner accepted VR for this milestone and reported excessive perceived headwind and weak climb. P2 starts with a measured flight investigation. The P1 flight build remains at `a756271`. Closure adds test coverage and documentation only.

## Exit criteria

The [P1 plan](../../implementation/paragliding/p1-first-desktop-flight.md) allows pending evidence to be recorded at closure. Approval is separate from individual test outcomes.

| Criterion | Result | Evidence and limits |
| --- | --- | --- |
| 1. Architecture | Pass | Unreal drift-point adapter smoke test, C API dependency check and the sport-free win-release-core suite passed. |
| 2. Terrain and vegetation | Pass at landscape vertices. Fail for a strict whole-surface sub-centimetre requirement | The local 4033-square export reports 3.75 mm maximum vertex error. Between vertices the sampled maximum is 1.123 m and RMSE is 8.94 cm. Check visual foot contact before P2 ground launch. The package uses 16K imagery derived from 20 cm IGN BD ORTHO and 64 full elevation tiles at startup. The generated vegetation layer has 100,000 placements with zero launch or landing rejects. The owner requested hiding placeholder trees. Shrubs and rocks remain visible. Cliff masking is classifier-based. |
| 3. Desktop loop | Pending evidence | Win64 Development starts in the ridge flight, the desktop capture shows live telemetry and the test suite covers controls, reset and wind switching. The owner accepted the current experience. No complete desktop landing, audio and restart checklist was supplied. |
| 4. Ridge advantage | Pass | The Unreal 15 s and C API 25 s comparisons both show a repeatable advantage over uniform wind. See measurements below. |
| 5. Determinism | Pass at the simulation boundary | Reset and replay checks passed. The added real-site test matched every post-step hash for 25,000 ticks with all four HUD and overlay flag combinations. Unreal separately checks the final overlay hash. This does not exercise actual headset button presses tick by tick. |
| 6. Handling and timing | Pending evidence | [Owner handling feedback](handling-feedback.md) and desktop frame timings recorded. Individual brake release, turn recovery, landing, headset timing and independent pilot feedback remain open. |

## Wind and climb

Both comparisons start at 285 m MSL, heading 95°, using the 180° wind at 6 m/s reference speed and symmetric 0.15 brakes.

| Pass | Ridge final MSL | Uniform final MSL | Ridge advantage | Actual ridge climb |
| --- | ---: | ---: | ---: | ---: |
| Unreal, 15 s | 289.72 m | 268.49 m | 21.23 m | 4.72 m |
| C API, 25 s | 289.342 m | 254.554 m | 34.788 m | 4.342 m |

The separate 0.10 hands-up C API run ended at 289.601 m after 25 s. North position changed from −90 to +31.13 m. At 5 and 25 s the northward wind was 7.54 and 7.56 m/s respectively, while the updraft fell from 1.50 to 1.26 m/s. At 25 s the wing sank through the air at 1.34 m/s and the vario read −0.08 m/s. A large advantage over uniform wind can coexist with very little absolute climb. This is a scripted observation, not a reconstruction of the owner flight.

## Desktop frame sample

RTX 5080, Ryzen 9 9950X, Windows 11, UE 5.8.4 Development, D3D12, 1600×900 offscreen, no headset or sound, default ridge start. Unreal CSV Profiler capture `Profile(20261220_141529).csv` in the local package's Saved/Profiling/CSV folder. Discard the first 300 frames, then take the next 1,500 rows (2.74 s). Percentiles use linear interpolation. Thread and GPU times overlap.

| Milliseconds | Median | p95 | p99 |
| --- | ---: | ---: | ---: |
| Frame | 1.768 | 2.289 | 2.600 |
| Game thread | 0.857 | 1.126 | 1.268 |
| Render thread | 1.770 | 2.282 | 2.587 |
| GPU | 0.712 | 0.898 | 0.987 |

This short launch sample excludes presentation, Link and stereo rendering. It establishes no VR or RTX 4070/5070 performance guarantee.

## Reproduction and effort

Use the approved local site data and the [regeneration steps](../../implementation/paragliding/p1-status.md). The last flight build passed all six Unreal tests. The real-site CTest can skip when inputs are missing, so verify that the hands-up samples appear.

```powershell
./scripts/ci.ps1
. ./scripts/dev-env.ps1
ctest --preset win-release -R windsim.p1.capi -V
./scripts/unreal.ps1 build
./scripts/unreal.ps1 test
./scripts/unreal.ps1 package
& ./build/packages/Windows/WindSimUE.exe -nohmd -graphicsadapter=0 -RenderOffscreen -windowed -ResX=1600 -ResY=900 -nosound -unattended -csvGpuStats -csvCompression=0 '-ExecCmds=csvprofile exitoncompletion,csvprofile frames=1800'
```

The legacy CLI run command reads top-level initial vectors and uniform wind. It returned identical traces for the two nested P1 scenarios. Use the C API and Unreal tests above until the CLI shares the scenario loader.

The task board records planning, terrain, simulation, Unreal host and verifier roles. Three subsequent visual commits and this closure review followed. The first P1 implementation commit at 08:49 CET and the timing capture at 14:15 CET span about 5 h 26 min on 20 December. This is an observed window including breaks and overlapping work. Exact agent session counts and active effort were not logged.

## P2 plan

Retain a provisional 6–8 weeks including hardware access and pilot scheduling. Reuse the current headset input, instrument strip and canopy visuals. Review the estimate after the first work package.

1. **Wind and flight instrumentation, 1 week.** Compare wind projections along the actual heading, cross-ridge drift, airspeed, sink and net climb across matched tracks and brake settings. Check the initial airspeed conversion in `windsim_capi.cpp`, which currently seeds ground velocity without adding the local wind. Align CLI and host scenario loading. Keep the existing comparison as a regression reference.
2. **Desktop launch and landing, 2–3 weeks.** Confirm the launch patch, compare terrain contact at launch and landing, then add simplified inflation, ground handling and repeatable transitions. Check brake release and turn recovery before deciding whether extra physics degrees of freedom are justified.
3. **Quest 3 integration, 1–2 weeks.** Exercise the same route, tracking loss, free look, recentering and controller inputs through launch and landing.
4. **Validation, 2 weeks.** Gather feedback from 2–3 pilots. Profile 72 and 90 Hz separately with CPU/GPU p99, missed frames and reprojection on named hardware. Keep target GPU sign-off open until tested. Continue the separate P0 consent and site evidence work.
