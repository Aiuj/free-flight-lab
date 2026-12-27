# P2 Owner & Pilot Validation Checklist — La Romanière (Desktop & Quest 3)

> **Important ([AGENTS.md §6](../../../AGENTS.md#6-unreal-engine-58)):** AI agents cannot wear the Quest 3 headset, judge VR comfort or flight handling feel, or confirm target-class GPU performance. Every check in this document requires human execution and stays `pending evidence` until filled in and signed off by the owner / pilots.
>
> **Hardware caveat ([general-design.md §8](../../design/general-design.md#8-performance--design-rules)):** The development workstation has an **NVIDIA RTX 5080**, which is faster than the **RTX 4070 / 5070** design target. All timings recorded on this workstation prove compatibility only; RTX 4070 / 5070 sign-off remains `pending evidence` until tested on a target-class GPU.
>
> **Privacy ([AGENTS.md §7](../../../AGENTS.md#7-data-privacy-and-the-network)):** Use anonymized pilot labels (`Owner`, `Pilot A`, `Pilot B`, `Pilot C`) when committing results. Never paste real pilot names, contact info, or files from `%WINDSIM_PRIVATE%` into this report.

---

## 0. Session Metadata (fill in per session)

| Field | Value |
|---|---|
| Date | `YYYY-MM-DD` |
| Tester label | `Owner` / `Pilot A` / `Pilot B` / `Pilot C` |
| Paragliding experience | `e.g. EN-B, 120 h, familiar with La Romanière: yes/no` |
| Build commit hash | `<git rev-parse --short HEAD>` |
| Package path | `build\packages\Windows\WindSimUE.exe` |
| CPU / RAM / GPU | `AMD Ryzen 9 9950X / 32 GB / NVIDIA RTX 5080` *(update if tested on RTX 4070/5070)* |
| Headset & link | `Meta Quest 3 via Link (USB / Air Link)` |
| Active OpenXR runtime | `C:\Program Files\Oculus\Support\oculus-runtime\oculus_openxr_64.json` |
| Link resolution & refresh | `72 Hz` or `90 Hz`, render resolution `<W×H>` |
| Quality profile | `Flat screen` / `VR comfort (72 Hz)` / `VR quality (90 Hz)` |

---

## 1. Pre-Flight Setup

1. Ensure no `UnrealEditor` process is running if you just rebuilt.
2. Verify the packaged build exists at `build\packages\Windows\WindSimUE.exe` (generated via `./scripts/unreal.ps1 package`).
3. **For Desktop testing:** launch without headset:
   ```powershell
   & .\build\packages\Windows\WindSimUE.exe -windowed -ResX=1600 -ResY=900 -nohmd -WindSimProfile=FlatScreen -log
   ```
4. **For Quest 3 PCVR testing:**
   - Connect Quest 3 via Meta Quest Link and verify the desktop is visible in Link.
   - In the Meta Quest Link PC app (**Devices → Quest 3 → Graphics Preferences**), set the target refresh rate explicitly (`72 Hz` for the **VR comfort** pass, `90 Hz` for the **VR quality** pass) and note the render resolution above.
   - Launch in VR mode with the matching profile flag:
     ```powershell
     # Run A — VR comfort (72 Hz)
     & .\build\packages\Windows\WindSimUE.exe -vr -WindSimProfile=VrComfort72Hz -log
     # Run B — VR quality (90 Hz)
     & .\build\packages\Windows\WindSimUE.exe -vr -WindSimProfile=VrQuality90Hz -log
     ```

### First flight on build `9c306a2`

Start on desktop. Check that the wind label reads **Soaring** and the wing starts on the ground. The banner at the top tells you the next action in each ground phase; in VR the same prompt appears at the bottom right of the instrument deck. Hold **I + Space** until airborne, then release both. In VR use **both grips + forward thumbstick**, then release both grips and center the stick. Leave the triggers released. Watch the altitude relative to launch (~251 m MSL). In the reference run the glider climbs above launch, then turns right at 20 seconds to follow the slope west. Ease off the turn once parallel to the ridge. Check the vario as you cross the thermal about 180 m west and 80 m south of launch. Its strength varies with simulation time.

For a straight glide to the landing reference, select **Practice** before launch. W (or the wind row of the flight menu) cycles Soaring → Practice → Ridge (WindNinja) → Soaring. Both training modes are synthetic. In flight the wind changes immediately. Restart to align the launch bearing.

In seated and standing modes, recenter with V or left Y while looking forward. After inflation, check that the risers are above and outside the neutral eye position. Look left and right during both shallow and banked turns. Confirm the lines remain above the harness, without crossing your face, and real head movement remains independent.

New in `9c306a2`, check in the headset:

- **Roll into and out of a turn.** Your head should stay in place while the horizon stays level. Before this build it swung about a metre sideways in a steep bank. Note whether turns now feel calmer.
- **Eye height.** Standing on launch the view is at 1.65 m. It lowers smoothly by 40 cm between 1 m and 5 m above the ground after liftoff, and rises again before touchdown. Note whether either transition is noticeable or uncomfortable.
- **Wing on the ground.** Before inflation, look back at the wing. It does not follow the slope and may float up to about 1 m above the grass. Note how much this disturbs you; fitting it to the terrain is a follow-up.

Both VR profiles start level with seated tracking. The 72 Hz profile also enables the vignette. Check the actual Link refresh setting first. Start with a stationary view, recenter, then check the hand positions. End the session at the first discomfort. Record the phase, settings and whether the packaged log shows `XR_ERROR_CALL_ORDER_INVALID`. Leave unfinished checks open.

### Control reference

| Action | Desktop (Keyboard) | Quest 3 Touch Controllers |
|---|---|---|
| Inflate (A-risers) | `I` | Dual Grips |
| Launch run / throttle | `Space` / `Up` | Thumbstick Forward |
| Brakes (L / R) | `Q` / `E` | Left / Right Triggers or Virtual Toggle Pull (`55 cm` below calibrated hands-up Z) |
| Weight shift / ground steer | `Left` / `Right` Arrows | Thumbstick X (plus opt-in calibrated headset lean `[L]`) |
| Recenter VR view & toggle neutral | `V` | Left `Y` |
| Cycle quality profile (`72 Hz` / `90 Hz` / `Flat`) | `P` | *(keyboard)* |
| Pilot view / chase view | `X` or `F2` | Right Thumbstick Click |
| Comfort toggles | `G` Vignette · `K` Stabilized Horizon · `B` Seated/Standing · `L` Calibrated Lean | *(keyboard or HUD)* |
| Start mode (Ground Launch ↔ Airborne Ridge) | `N` | *(keyboard)* |
| Toggle wind (ground starts use Soaring → Practice → Ridge, airborne starts use Uniform ↔ Ridge) | `W` | Flight menu |
| Open / close the flight menu | `Tab` or `F1` | Right `B` or left Menu |
| Restart session | `R` | Flight menu, with confirmation in flight |
| Toggle HUD | `H` | *(keyboard)* |
| Show / hide flight path and aerology together | `O` | Left `X` |

---

## 2. Desktop Launch-to-Landing Checklist

Run the full route from Barres Rouges Launch (FFVL 1875) through ridge passes to Landing (FFVL 1876), then restart. For the equal-speed comparison, select the airborne start with `N`. Repeat the ridge pass with **Ridge** wind (`180° @ 6 m/s` WindNinja) and **Uniform** wind (`180° @ 6 m/s`) using the runtime wind toggle.

| # | Check | Steps | Expected behaviour | Result (`pass`/`fail`/`pending evidence`) | Notes / observations |
|---|---|---|---|---|---|
| D1 | **Launch patch & ground contact** | Spawn at Launch 1875 in `ground_ready` state. Look down and around the launch slope. | Pilot feet sit cleanly on the Barres Rouges launch slope (no floating > 10 cm or sinking through terrain); Launch 1875 is clear of vegetation. | `pending evidence` | |
| D2 | **Simplified inflation & ground handling** | Initiate inflation, apply small brake/weight corrections on the ground, and observe canopy/lines. | Canopy rises smoothly above the pilot (`ground_ready -> inflating`), responds predictably to ground-handling inputs without violent jitter or explosion. | `pending evidence` | |
| D3 | **Foot launch transition** | Commit to launch down-slope into the southerly wind until airborne. | Smooth transition `inflating -> airborne`; airspeed and vario stabilize cleanly without an artificial impulse spike. | `pending evidence` | |
| D4 | **Ridge passes & perceived wind/climb** | Fly along the Barres Rouges ridge in **Ridge** wind, then toggle to **Uniform** wind (`W`) and repeat on a similar heading. | Noticeable ridge lift along the windward slope in Ridge mode vs steady sink in Uniform mode; perceived headwind/drift matches HUD wind and groundspeed. | `pending evidence` | |
| D5 | **Brake release & turn recovery** | Apply symmetric brake (30–50%) then release cleanly; enter a 180° turn with left brake + weight shift, then release and counter-brake to level flight. | Smooth pitch-forward and energy recovery on brake release; predictable turn entry and clean exit without uncommanded oscillation or divergence. | `pending evidence` | |
| D6 | **Audio cues** | Listen during climb, sink, and speed-bar / brake changes. | Vario tone tracks vertical speed (climb beep vs sink); wind rush scales with airspeed without clipping or glitches. | `pending evidence` | |
| D7 | **Landing approach & touchdown** | Glide out to Landing 1876, flare smoothly, and touch down. | Landing field is clear; smooth transition `airborne -> landed` at ground contact without bouncing through terrain. | `pending evidence` | |
| D8 | **Restart & overlay invariance** | Press Restart (`R`) after landing; toggle recorded path overlay (`O`) and HUD (`H`). | Session cleanly resets to Launch 1875 (`ground_ready`) with identical initial conditions; overlays toggle cleanly without disturbing flight. | `pending evidence` | |

---

## 3. Quest 3 PCVR Controls, Safety & Comfort Checklist

Run the same launch-to-landing route in Quest 3 PCVR. Test both **VR comfort (72 Hz)** and **VR quality (90 Hz)** profiles.

| # | Check | Steps | Expected behaviour | Result (`pass`/`fail`/`pending evidence`) | Notes / observations |
|---|---|---|---|---|---|
| V1 | **OpenXR session & stereo clarity** | Launch with `-vr`, put on Quest 3, inspect terrain, canopy, lines, and lower VR instrument strip. | Clean stereo rendering (no eye mismatch, no Lumen/RT artifacts); instrument strip readable without blocking forward sightline; left-stick click toggles HUD. | `pending evidence` | |
| V2 | **Recentering (seated & standing)** | Trigger the VR recenter action while seated, then shift posture and recenter again. | Horizon and forward cockpit/harness reference snap cleanly to current head pose without disturbing wing heading or simulation state. | `pending evidence` | |
| V3 | **Free-look isolation from steering** | In straight trim flight, look 90° left, 90° right, straight up at the canopy, and down at the landing field (with headset-lean weight shift OFF). | Wing maintains straight flight; looking around **never** steers or rolls the wing. | `pending evidence` | |
| V4 | **Controller brakes & haptic feedback** | Pull left, right, and symmetric virtual brake toggles through 0–100% travel. | Smooth brake response matching toggle travel; controller vibration scales noticeably and comfortably with brake travel/pressure. | `pending evidence` | |
| V5 | **Stick weight shift & optional calibrated lean** | Test stick weight shift first; then enable optional calibrated headset lean, calibrate neutral, and lean left/right. | Stick weight shift produces smooth banked turns; calibrated lean works predictably and returns to neutral when upright without interfering with pure head rotation. | `pending evidence` | |
| V6 | **Controller tracking-loss handling** | During steady flight (and once during a gentle turn), occlude one or both Touch controllers (e.g. behind back or under desk) for 3–5 s, then bring back into view. | Lost tracking is detected immediately; HUD displays a clear tracking-loss warning; brake/weight inputs hold safely or neutralize smoothly with **no violent snap** on loss or recovery. | `pending evidence` | |
| V7 | **Canopy & lines visuals (ground to air)** | Look up during `ground_ready`, `inflating`, `airborne` (turns + symmetric brake), and `landed`. | Canopy and suspension lines visibly reflect inflation, brake trailing-edge deflection, and landed collapse without detaching or clipping the camera. | `pending evidence` | |
| V8 | **Comfort options** | Toggle dynamic vignette, stabilized horizon (on by default in VR), and seated mode during launch, turns, and landing. | Each option visibly activates, reduces discomfort during high-yaw/pitch transitions, and leaves flight controls responsive. | `pending evidence` | |
| V9 | **VR launch-to-landing completion** | Complete full sequence: inflate → launch → ridge passes → glide to Landing 1876 → flare/land → restart in Quest 3. | Entire loop completes without removing the headset or developer intervention. | `pending evidence` | |

---

## 4. Separate 72 Hz vs 90 Hz Profiling Protocol & Results

Per [general-design.md §8](../../design/general-design.md#8-performance--design-rules), profile the **same scripted or standardized launch-to-landing route** at **72 Hz ("VR comfort")** and **90 Hz ("VR quality")** separately, recording CPU/GPU p99, missed frames, and reprojection (ASW) on named hardware.

### 4.1 How to capture profiling data

1. Set the Meta Quest Link refresh rate to **72 Hz** (Run A) or **90 Hz** (Run B).
2. Enable the **Oculus Debug Tool → Visible HUD → Performance** (or Performance Summary) to read live **App Motion-to-Photon Latency**, **Dropped / Missed Frames**, and **ASW / Reprojection %**.
3. Launch with CSV GPU profiling enabled to record exact frame/thread/GPU percentiles (saved under `build\packages\Windows\WindSimUE\Saved\Profiling\CSV\`):
   ```powershell
   # Desktop offscreen automated baseline (already captured below for RTX 5080):
   ./scripts/unreal.ps1 profile -QualityProfile FlatScreen -ProfileFrames 1800

   # VR 72 Hz comfort manual route capture:
   & .\build\packages\Windows\WindSimUE.exe -vr -WindSimProfile=VrComfort72Hz -csvGpuStats -csvCompression=0 "-ExecCmds=csvprofile start"

   # VR 90 Hz quality manual route capture:
   & .\build\packages\Windows\WindSimUE.exe -vr -WindSimProfile=VrQuality90Hz -csvGpuStats -csvCompression=0 "-ExecCmds=csvprofile start"
   ```
   Fly the standardized 90–120 s route (Launch 1875 → 2 ridge passes → Landing 1876), then stop capture (`csvprofile stop` or exit cleanly). Discard the first 300 startup frames when computing median / p95 / p99.

### 4.2 Timing & Reprojection Table — Workstation (**RTX 5080**, compatibility only)

> Frame budgets: **72 Hz = 13.89 ms/frame**, **90 Hz = 11.11 ms/frame**.

| Profile & Hardware | Refresh / Budget | Frame Median / p95 / p99 (ms) | Game Thread p99 (ms) | Render Thread p99 (ms) | GPU p99 (ms) | Missed / Dropped Frames | Reprojection / ASW (%) | CSV File / Source | Status |
|---|---|---|---|---|---|---|---|---|---|
| **Flat screen** (RTX 5080, 1600×900 offscreen, `4561b7c`) | Desktop | `1.615 / 1.987 / 2.200` | `0.913` | `2.188` | `1.030` | N/A (offscreen) | N/A | `scripts/unreal.ps1 profile` (1,500 frames post-300 warmup) | Recorded (offscreen only; not VR) |
| **VR comfort** (RTX 5080, Quest 3 Link) | 72 Hz (`13.89 ms`) | `<med> / <p95> / <p99>` | `<ms>` | `<ms>` | `<ms>` | `<n>` | `<%>` | `<filename.csv>` | `pending evidence` |
| **VR quality** (RTX 5080, Quest 3 Link) | 90 Hz (`11.11 ms`) | `<med> / <p95> / <p99>` | `<ms>` | `<ms>` | `<ms>` | `<n>` | `<%>` | `<filename.csv>` | `pending evidence` |

### 4.3 Target-Class GPU Sign-Off (**RTX 4070 / 5070**)

| Profile & Target Hardware | Refresh / Budget | Frame p99 (ms) | CPU / GPU p99 (ms) | Missed Frames | Reprojection (%) | Status |
|---|---|---|---|---|---|---|
| **VR comfort** (RTX 4070 or 5070, Quest 3 Link) | 72 Hz (`13.89 ms`) | `—` | `—` | `—` | `—` | **`pending evidence`** *(target GPU not yet tested)* |
| **VR quality** (RTX 4070 or 5070, Quest 3 Link) | 90 Hz (`11.11 ms`) | `—` | `—` | `—` | `—` | **`pending evidence`** *(target GPU not yet tested)* |

*Note (design §9 P2):* Keep the 90 Hz target open if only the 72 Hz comfort profile passes.

---

## 5. Multi-Pilot Comfort & Handling Feedback (2–3 Pilots)

Collect independent evaluations from **2–3 paraglider pilots** (including owner if applicable, plus 1–2 additional pilots) covering desktop and Quest 3. Rate comfort on a 1–5 scale (`1 = severe discomfort / stopped early`, `3 = mild discomfort in turns/launch`, `5 = completely comfortable throughout`).

| Pilot ID | Experience | Launch & Inflation Feel | Perceived Wind & Ridge Climb | Brake Release & Turn Recovery | Landing & Flare Feel | VR Comfort 72 Hz (1–5) | VR Comfort 90 Hz (1–5) | Physics Fidelity Gaps (8–9 DOF needed?) | Overall Verdict |
|---|---|---|---|---|---|---|---|---|---|
| `Owner` | `<hours / wing>` | | | | | | | | `pending evidence` |
| `Pilot A` | `<hours / wing>` | | | | | | | | `pending evidence` |
| `Pilot B` | `<hours / wing>` | | | | | | | | `pending evidence` |
| `Pilot C` *(optional)* | `<hours / wing>` | | | | | | | | `pending evidence` |

### Summary of Open Findings & Decisions for P3

- **Comfort issues observed (launch / turns / landing):** `pending evidence`
- **Handling / physics gaps observed:** `pending evidence`
- **Decision on 8–9 DOF / multi-section wing increments:** `pending evidence` *(defer unless pilot feedback shows a measured gap)*
