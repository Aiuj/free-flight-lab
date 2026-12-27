# P0-G3 Headset Compatibility Report

> **Executor: `A→O` (Agent prepared build & HUD fix; Owner wore Quest 3 headset and confirmed VR display).**
> Per [AGENTS.md §6](../../../AGENTS.md#what-an-agent-cannot-verify), only owner-confirmed items are marked `pass`; unmeasured items remain `pending`.

| Field | Value |
|---|---|
| Report status | `in progress` (VR rendering in Quest 3 confirmed by owner; HUD repositioned into VR FOV; optional timing/controller checks still pending) |
| Test date | `2026-12-19` |
| Git commit / build ID | `a4ef957` (initial VR check) → updated with VR HUD centering fix |
| Packaged build command | `scripts/unreal.ps1 package` |

---

## 1. Hardware and Software Environment

> **GPU Disclaimer (AGENTS.md §6 & Design §8):** Measurements on the workstation's **NVIDIA RTX 5080** demonstrate compatibility only and **do not** prove that the design target (RTX 4070 / 5070 at 90 Hz) is met.

| Item | Value |
|---|---|
| OS | Windows 11 Pro |
| CPU / RAM | AMD Ryzen 9 9950X / 32 GB RAM |
| GPU (measured on) | NVIDIA RTX 5080 |
| NVIDIA driver version | `32.0.16.2147` |
| Unreal Engine version | `5.8.4` (Changelist `58902052`) |
| OpenXR plugin | Built-in UE 5.8 `OpenXR` + `XRBase` (no Meta XR plugin in P0) |
| Active OpenXR runtime | `C:\Program Files\Oculus\Support\oculus-runtime\oculus_openxr_64.json` |
| Meta Horizon Link version | _Record before P2 benchmark_ |
| Headset model & firmware | Meta Quest 3 (Link) |
| Connection type | Meta Quest Link |
| Rendering constraints verified | No Lumen, no ray tracing (`Config/DefaultEngine.ini`) |

---

## 2. Launch Command & Evidence

Launched via VS Code configuration `WindSimUE — VR (Quest 3 / OpenXR)`:
```powershell
.\build\packages\Windows\WindSimUE.exe -vr -log
```

- [x] Packaged build starts without fatal error
- [x] OpenXR plugin mounted and VR display rendered in Meta Quest 3 (confirmed by owner)
- [x] `libwindsim` C API v0.1.0 initialized and `/Game/Maps/P0_SmokeTest` loaded

---

## 3. Owner In-Headset Checklist (Owner Confirmed)

| Check | Result (`pass` / `fail` / `pending`) | Notes |
|---|---|---|
| Stereo rendering displays cleanly in Quest 3 (virtual environment visible in headset) | `pass` | Confirmed by owner on 2026-12-19 ("can see the same empty virtual env using the VR headset") |
| HUD readability & placement in VR FOV | `fixed — recheck` | Initial top-left `(24, 24)` Canvas HUD was too high / outside Quest 3 FOV; updated `AWindSimHUD` to center horizontally and place at `56%` vertical when `bHmdActive` is true |
| 6-DOF head tracking responds smoothly (rotation + translation) | `pending` | Confirm during next VR launch |
| Left & right Quest 3 controller poses track accurately | `pending` | Confirm during next VR launch |
| Recentering (`[R]` key / Oculus button hold) works as expected | `pending` | Confirm during next VR launch |
| Comfort / visual sanity check | `pending` | Confirm during next VR launch |

---

## 4. Empty-Scene Frame Timing Observation (For ADR-0006)

Measured on **NVIDIA RTX 5080** (compatibility observation only; final forward vs deferred decision happens in P2):

| Rendering Path | Target Refresh Rate | Mean Frame Time (ms) | p99 Frame Time (ms) | GPU Time (ms) | Game Thread (ms) | Notes |
|---|---|---|---|---|---|---|
| **Forward (MSAA)** | 90 Hz (11.1 ms budget) | _Pending_ | _Pending_ | _Pending_ | _Pending_ | Read from HUD once rechecked in VR |
| **Deferred** | 90 Hz (11.1 ms budget) | _Pending_ | _Pending_ | _Pending_ | _Pending_ | |

---

## 5. Owner Sign-Off

- Owner: Confirmed VR display in Quest 3 on `2026-12-19`
- Follow-up notes: Repackaged `WindSimUE.exe` with centered lower-eye-level VR HUD placement (`WindSimHUD.cpp`).
