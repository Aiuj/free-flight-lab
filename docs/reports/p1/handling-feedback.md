# La Romanière flight checks

## P0 and P1 review, 2026-12-20

P0 still needs the headset/controller checks, pilot evidence and clean-checkout review. The P0 smoke map has a separate world panel. The screenshot issue concerns the P1 flight pawn. Automated flight and replay checks cannot establish handling quality or comfort.

The P1 heightmap already spans 5.2 km. The earlier 8192-pixel mosaic averaged 63.5 cm per texel and forced trilinear filtering. The new 16384-pixel mosaic averages 31.7 cm per texel from the same 20 cm IGN tiles. A full BC1 mip chain costs about 171 MiB resident, up from 43 MiB. The overview-only fallback remains 4096 pixels. For finer close-ups, use streaming native-resolution tiles and ground materials. Enlarging the same image further cannot reveal new ground detail.

The visual layer now contains 13,836 pines, 10,151 oaks, 75,677 shrubs and 336 rocks. The shapes and positions are procedural approximations from RGB and slope, with no change to ground contact. The owner preferred the photographic canopy. Both placeholder tree layers are hidden in flight. Measured tree positions and heights would require additional data as discussed in [ADR 0008](../../decisions/0008-p1-terrain-ortho-vegetation-pipeline.md).

## Owner acceptance, 2026-12-20

The owner accepted VR for P1 after the lower instrument strip and removal of the placeholder trees. The remaining handling complaint was excessive perceived headwind and difficulty gaining height. This was an owner flight observation. Wind mode, heading, control history and timing were not recorded for that flight.

The repeatable hands-up ridge pass gained 4.60 m over 25 seconds, averaging just 0.18 m/s. At the 25-second sample the local updraft was 1.26 m/s and air-relative sink was 1.34 m/s. This leaves a slight descent even in rising air. The 95° starting heading is nearly across the southerly wind. The northward component cannot be treated as a measured headwind without the instantaneous heading.

See the [exit report](exit-report.md) for the comparison, hardware timings and P2 work. No wind strength, lift multiplier or wing parameters changed for acceptance.

## Next pilot session

Record the build, wind mode, heading, brakes, airspeed, groundspeed, local wind, sink and vertical speed together. Repeat the same route with ridge and uniform wind. Compare landing approach, brake release, turn entry and recovery, audio cues, restart and recenter. These individual manoeuvres have no separate owner result yet. Record headset frame times and comfort separately at 72 and 90 Hz.
