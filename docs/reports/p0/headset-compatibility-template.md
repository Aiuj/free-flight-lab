# P0-G3 Headset Compatibility Report (Template)

> **Executor: `A→O` (Agent prepares build & log evidence; Owner wears headset and signs off).**
> Copy this template to `docs/reports/p0/headset-compatibility.md` when executing P0-G3.
> Per [AGENTS.md §6](../../../AGENTS.md#what-an-agent-cannot-verify), an agent may fill in the environment table and log evidence, but **must never mark headset tracking, visuals, or comfort as `pass`**. Only the owner signs off those fields.

| Field | Value |
|---|---|
| Report status | `pending evidence` (update to `pass` / `fail` after owner sign-off) |
| Test date | _YYYY-MM-DD_ |
| Git commit / build ID | _TBD_ |
| Packaged build command | `scripts/unreal.ps1 package` |

---

## 1. Hardware and Software Environment

> **GPU Disclaimer (AGENTS.md §6 & Design §8):** Measurements on the workstation's **NVIDIA RTX 5080** demonstrate compatibility only and **do not** prove that the design target (RTX 4070 / 5070 at 90 Hz) is met.

| Item | Value |
|---|---|
| OS | Windows 11 Pro |
| CPU / RAM | AMD Ryzen 9 9950X / 32 GB RAM |
| GPU (measured on) | NVIDIA RTX 5080 |
| NVIDIA driver version | _e.g. 32.0.16.2147 (confirm before test; freeze during campaign)_ |
| Unreal Engine version | `5.8.4` (Changelist `58902052`) |
| OpenXR plugin | Built-in UE 5.8 `OpenXR` (no Meta XR plugin in P0) |
| Active OpenXR runtime | `C:\Program Files\Oculus\Support\oculus-runtime\oculus_openxr_64.json` |
| Meta Horizon Link version | _TBD (record before test)_ |
| Headset model & firmware | Meta Quest 3 — firmware _TBD_ |
| Connection type | USB 3 Link cable _(do not use Air Link for measurements)_ |
| Rendering constraints verified | No Lumen, no ray tracing (`Config/DefaultEngine.ini`) |

---

## 2. Automated Log Evidence (Agent)

Command run to launch packaged build in VR mode:
```powershell
# Exact command & arguments used
```

- [ ] Packaged build starts without fatal error
- [ ] Log confirms Meta OpenXR runtime selected (`oculus_openxr_64.json`)
- [ ] Log confirms OpenXR session created and transitioned to `XR_SESSION_STATE_READY` / `FOCUSED`
- [ ] Relevant log excerpt pasted below (no private paths/user identifiers):

```text
<paste OpenXR init & session log lines here>
```

---

## 3. Owner In-Headset Checklist (Owner Only)

Put on the Meta Quest 3 connected via USB 3 Link cable and verify each item in the minimal P0 level:

| Check | Result (`pass` / `fail` / `pending`) | Notes |
|---|---|---|
| Stereo rendering displays cleanly in both eyes (no inverted eye / black screen / severe flicker) | `pending` | |
| 6-DOF head tracking responds smoothly (rotation + translation) | `pending` | |
| Left & right Quest 3 controller poses track accurately | `pending` | |
| Recentering (Oculus button hold / recenter action) works as expected | `pending` | |
| Comfort / visual sanity check (no obvious reprojection artifacts in empty scene) | `pending` | |

---

## 4. Empty-Scene Frame Timing Observation (For ADR-0006)

Measured on **NVIDIA RTX 5080** (compatibility observation only; final forward vs deferred decision happens in P2):

| Rendering Path | Target Refresh Rate | Mean Frame Time (ms) | p99 Frame Time (ms) | GPU Time (ms) | Game Thread (ms) | Notes |
|---|---|---|---|---|---|---|
| **Forward (MSAA)** | 90 Hz (11.1 ms budget) | _TBD_ | _TBD_ | _TBD_ | _TBD_ | |
| **Deferred** | 90 Hz (11.1 ms budget) | _TBD_ | _TBD_ | _TBD_ | _TBD_ | |

---

## 5. Owner Sign-Off

- Owner: _TBD_
- Date: _TBD_
- Overall P0-G3 verdict (`pass` / `fail` / `pending evidence`): **`pending evidence`**
- Follow-up notes for P1 / P2: _TBD_
