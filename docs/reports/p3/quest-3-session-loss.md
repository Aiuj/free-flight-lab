# Quest 3 sessions that end after a few minutes

Investigated on 2026-12-23 from the logs of 2026-12-21 and 2026-12-22. GPU: RTX 5080.

## Finding

**The simulator did not crash. The headset link dropped, and Unreal then closed the program by design.**

| Evidence | Detail |
|---|---|
| Simulator log | On 22 December at 22:26:08 the OpenXR runtime reported `XR_ERROR_SESSION_LOST`. Unreal then logged `FOpenXRHMD is requesting app exit`. No fatal error, and memory stayed flat near 1.7 GB |
| Other sessions | Four VR sessions ended through the same runtime-driven exit: 21 December 19:28, 22 December 19:06, 22:26 and 22:32 |
| Meta service log | Sessions ran on Air Link over Wi-Fi. At 22:25:18 and 22:36:24 the PC started dropping late frames. About 4 s later the link timed out. The headset came back after about 44 s and 70 s |
| Windows | No GPU driver reset and no hardware error that evening |

**Not known:** whether the Wi-Fi link failed or the headset itself restarted. The PC logs look the same in both cases.

## Possible contributors (not proven)

1. **Wi-Fi.** Air Link stops when packets stop for a few seconds.
2. **VPN.** One was active and Meta reports it as detected. A DNS lookup also timed out at 22:26:02.
3. **Graphics memory.** 13.6 of 16.3 GB was in use without the simulator during this investigation, 11.4 GB of it by a virtual machine. It is not known whether that machine ran during the flights.

## Changes in the program

- A lost link now pauses the flight and shows a message on the PC screen. When the headset returns, VR restarts and the flight waits in the menu. Without a headset the paused program closes after 3 minutes.
- Limit: if the OpenXR runtime itself restarts, Unreal must still close.
- A `VR health` line every 30 s logs frame time, memory, GPU memory and focus, to compare with the next loss.
- The wing lines and the pilot's body reuse their graphics buffers instead of creating new ones as the hands move.

None of this has been tested with a real headset loss.

## Steps for the owner

Change one thing at a time and fly 15 minutes each time.

1. Use a **USB Link cable** instead of Air Link. If the losses stop, the Wi-Fi link was the cause.
2. On Air Link: turn the VPN off, connect the PC by Ethernet and stay on 5 or 6 GHz near the router.
3. Stop virtual machines that use the GPU before flying.
4. Fly with `-WindSimProfile=VrComfort72Hz`.
5. When it stops, look at the headset. **Meta logo at start-up** means the headset restarted. The Quest home screen means only the link was lost.
6. Keep the log of that flight, in `Saved/Logs`.
