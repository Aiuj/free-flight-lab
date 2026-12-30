# Player guide

How to install and fly Free Flight Lab on a Windows PC, on the screen or in a VR headset. No programming tool is needed.

> **This is only a simulator, with an educational purpose.** The sites, the air and the wing are estimates. Never rely on it for a flight at a real site. Read the [disclaimer](../DISCLAIMER.md).

The game is in French and in English. On the first start it follows the language of Windows. To change it, use the row *Langue / Language* of the main menu. This guide gives the English labels in *italics*.

## 1. Get the game

Download the alpha from the [releases page](https://github.com/Aiuj/free-flight-lab/releases). It is a trial version with La Romanière. The game downloads Annecy and Moustiers – Verdon when you choose them.

To build it yourself, follow [Building from source](setup/building-from-source.md).

## 2. What you need

| | Screen | VR |
|---|---|---|
| System | Windows 10 or 11, 64-bit | Same |
| Graphics card | DirectX 12. Aimed at an RTX 4070, only measured on an RTX 5080 | Same. VR needs more power |
| Disk | About 1 GB, and 0.5 GB for each other site | Same |
| Controls | Keyboard, or an Xbox-type gamepad | Two OpenXR motion controllers (Touch, Valve Index, Vive, WMR) |
| Headset | None | Any OpenXR PCVR headset (SteamVR or Meta Horizon Link; tested on Meta Quest 3) |
| Network | Only to download a site, once | Only to download a site, once. Air Link / Steam Link use your Wi-Fi |

- The game does not run on a standalone headset alone: the PC does the work.
- Only the Meta Quest 3 has been physically tested so far. Controller bindings for Valve Index, HTC Vive and Windows Mixed Reality are included via OpenXR, and feedback from those headsets is welcome.
- Tell us how your graphics card does. This table will improve with your reports.

## 3. Install

The game comes as an installer, `FreeFlightLab-<version>-win64-setup.exe`.

1. Run it. It asks for no administrator rights, and installs for your Windows account only, in `%LOCALAPPDATA%\Programs\FreeFlightLab`. Keep a folder where you can write.
2. Windows may say that it protected your PC, because the installer is not signed. If you got it from the releases page, choose **More info**, then **Run anyway**.
3. Choose how you want to play. **On the PC screen**: the shortcuts start the game on the screen, and a second one, **Free Flight Lab (VR headset)**, starts it in VR. **In a VR headset**: the shortcuts start it in VR, a second one, **Free Flight Lab (screen)**, starts it on the screen, and the game is added to your **Steam** library, to **SteamVR** and to the **Meta Horizon Link** library when they are installed. If Steam is open, the installer offers to close it and open it again: Steam shows the game only after that. Run the installer again to change.
4. Start the game from the Start menu: **Free Flight Lab**.

### Flying sites

The installer holds La Romanière. The other sites are on the map too, and the game downloads one when you choose it: click it, then **Go to the launch**. The page shows the size and the progress, and the site opens when it is ready. Press the button again to stop; the download goes on from there next time.

A site is about 500 MB. Once it is there, it stays and works without a network. The game uses the network for this only, and sends nothing about you. The files come from GitHub.

To free the space, close the game and delete the folder of the site in `sites` and in `WindSimUE\Content\Paks\sites`.

### Update or remove the game

To remove it, open **Settings → Apps** in Windows. Your settings and flights stay in `%LOCALAPPDATA%\Programs\FreeFlightLab\WindSimUE\Saved`: delete that folder if you do not want them. To update, run the newer installer over the old one. It keeps the sites that still work with the new version. The game downloads the others again when you choose them.

Below, paths such as `WindSimUE\Saved` start in the folder of the game, `%LOCALAPPDATA%\Programs\FreeFlightLab`.

## 4. Play on the screen

Double-click **FreeFlightLab.exe**. The game opens in full screen on the map. **F** switches to a window.

It always opens on the screen this way, even with a headset plugged in.

## 5. Play in VR (SteamVR or Meta Horizon Link)

The simulator uses **OpenXR** and works with any PCVR headset whose runtime is set as the active OpenXR runtime.

**With SteamVR (Valve Index, HTC Vive, Bigscreen Beyond, PSVR2 PC adapter, Quest via Steam Link / Virtual Desktop, etc.):**

1. Install **SteamVR**, connect your headset, and in SteamVR **Settings → OpenXR**, make **SteamVR** the active OpenXR runtime.
2. Start SteamVR. If you chose VR at install, **Free Flight Lab** appears in your Steam and SteamVR libraries. If it does not, quit Steam (menu **Steam → Exit**, closing its window is not enough) and open it again. You can also launch it from the Start menu (**Free Flight Lab (VR headset)**) or `LANCER-EN-VR.bat`.

**With Meta Horizon Link (Meta Quest 3):**

1. Install **Meta Horizon Link** on the PC and connect the Quest 3. A USB 3 Link cable is the most stable. Air Link works over Wi-Fi, best with the PC on Ethernet.
2. In the Link app, under **Settings → General**, make Meta Horizon Link the active **OpenXR Runtime**.
3. Start Link in the headset, so that you see the Link home.
4. If you chose VR at install, quit Link on the PC and open it again after the install, then start **Free Flight Lab** from the Link library or from the Start menu. Otherwise double-click **Free Flight Lab (VR headset)** or **LANCER-EN-VR.bat**. All start the game with the option `-vr`.

Put the headset on, sit down, and press **Y** on the left controller (or **Left B** on Valve Index, or **V** on the keyboard) to recentre the view.

If your folder has no `LANCER-EN-VR.bat`, make a shortcut to `FreeFlightLab.exe` and add ` -vr` at the end of its *Target*.

The Windows game skips **OpenXR Toolkit** by default. A Quest 3 user reported crashes near takeoff with this add-on enabled in SteamVR. SteamVR and OpenXR still work, and other games keep their settings. To try the Toolkit at your own risk, add `-AllowOpenXRToolkit` after `-vr` in the shortcut or Steam launch options. This respects your existing Toolkit settings. Remove the flag to restore the bypass.

**In the menus**, point the right controller at a row or at a pin on the map and pull the trigger. Hold the trigger on a 3D model to turn it. The stick and A also work. **B** goes back.

**For comfort:**

- Play seated, and start with short flights in calm air.
- The game starts at 72 Hz with a darker edge in turns. For 90 Hz on a strong PC, add ` -WindSimProfile=VrQuality90Hz` after `-vr`.
- Spirals, stalls and the outside view are the most likely to make you sick.
- Stop at the first discomfort. Forcing makes it last longer.

If the headset loses the link, the flight pauses and waits for it in the menu. With no headset for 3 minutes, the game closes.

## 6. Your first flight

1. On the map, click a site. **Annecy - Planfait** is a good first one. Its launches show on the map, and its settings open on the right.
2. Set *Guided flight* to *YES*, and leave the wind as proposed. To use another launch, click it on the map.
3. Open *Show controllers and keyboard* to see every button.
4. Choose *GO TO THE LAUNCH*, and follow the instructions on the screen, one at a time, down to the landing.
5. Follow the arrows. They always show during a guided flight: magenta to the next goal, violet for the turns that lose height, white for the final. A sign on each goal says what to do there and how far it is.
6. To see the air as well, press **Y** (left **X** in VR). Section 8 explains its colours.

What happens in short:

| Step | What to do |
|---|---|
| Raise the wing | Hold **I** (gamepad **X**, or both grips in VR) until it is above you |
| Check it | If it shoots ahead of you, brake a little (**S**) |
| Run | Hold **Space** (or push the stick forward) until you fly clear of the slope |
| Turn | Pull the brake on the side you want to go, and lean the same way |
| Stay up | Fly along the slope that faces the wind, or circle where the vario beeps |
| Land | Face the wind, hands up, then pull both brakes fully just above the ground |

For an easy start, choose the *Type of day* called *Calm morning*. At *Start*, *In flight* skips the take-off, and *High up* gives room to try manoeuvres.

**Taking off well.** The wind and your run both fill the wing.

- **No wind:** run while you raise the wing, and keep running. The run is long on a gentle slope. A little wind makes it much shorter.
- **Your feet touch again:** keep running. The run is not the speed bar: that starts only when you release and push again in flight.
- **Strong wind:** the wing rises fast. Release **I** early and brake, or it shoots ahead and folds. Then let it fall behind you and start again.
- **Without wind or speed** the wing comes down again, and full brakes bring it down too.
- **Facing the wing:** turn round with the arrows (stick to the side) before you raise it. Watch it rise, turn back, then run.

## 7. Controls

The game shows them: *Show controllers and keyboard*, in every menu. The Quest 3 controllers and the gamepad are 3D models with the action of each button. Drag to turn them, and point at a label to find its button. The keyboard is a list.

| Action | Keyboard | Gamepad | Quest 3 |
|---|---|---|---|
| Left, right brake | Q, E (S for both) | LT, RT | Left, right trigger |
| Lean in the harness | Left, right arrows | Left stick, sideways | Either stick, sideways |
| Run, then speed bar | Space | Left stick, forward | Either stick, forward |
| Raise the wing | Hold I | Hold X | Hold both grips |
| Big ears | Page Down | LB | Right A |
| B-stall | Hold End | Hold RB | Take the risers up high with both grips, squeeze both triggers, pull down |
| Reserve parachute | Hold Delete for 1 s | Hold both stick clicks for 1 s | Take the red handle at your right hip with the grip, pull it away |
| Pilot or outside view | X | Y | Click the right stick |
| Look around | Mouse | Right stick | Your head |
| Recentre the view | V | | Left Y |
| See the air (wind, slope lift, thermals, rotors) | Y (O adds your track) | | Left X |
| Vario: zoom | F3 | | Click the left stick |
| Vario sound | M | | In the menu |
| Flight menu | Tab | Back or Start | Right B, or left Menu |

- **Big ears:** a short press keeps them folded, the next one opens them. A long press folds them only while you hold it. Add the speed bar and lean at the same time to go down and steer.
- **R** goes back to the take-off. **Esc** goes back in the menus. **In flight, Esc closes the game.**
- The letters are those printed on your keys, on AZERTY and QWERTY.
- In VR, *Brakes* on the page of the site chooses between the triggers and pulling the handles by hand. *Lean* lets you lean with your body in flight. It is on at first. On the ground, only the stick turns you.

## 8. Sites, air and wing

| Site | Launches | In the trial folder |
|---|---|---|
| La Romanière – Barres Rouges (Provence) | 1 | Yes |
| Annecy (Planfait, Forclaz, Semnoz, Entrevernes) | 4 | Yes |
| Moustiers – Verdon (Montdenier, Courchon, Aiguines: Les Vernis and Le Puits). Uniform wind, not computed over the relief | 4 | Yes |

The panel beside the map sets the wind, hour, month and thermals. *All settings, on the spot* opens the page of the site, which adds the sky, the rotor alert and the fine settings of the air. There, *Slope lift* is *Easy* at first, to stay up without trouble. *Realistic* uses WindNinja as a reference. Lift develops in front of steep faces and is generally weaker than in *Easy*. A compass shows whether the wind suits the launch: green is good, orange is difficult, red is no. *Route* adds a route with beacons, against the clock. Magenta arrows lead to the next beacon and violet ones to those after it. A sign gives its name and distance. Turn *Guided flight* off to see them. *Guided flight* turns itself off after your first complete one. At La Romanière, choose *Le tour des Opies* for a 5.3 km circuit. Turn right from launch to reach the rock band, climb north to the Opies, fly west along the ridge, then head out over the plain and return along the relief. The route can require thermals.

*Rotor alert* warns of rotors behind the relief. A real pilot sees none of these aids.

The air button shows the air, never the way to go. A legend at the bottom of the screen repeats these colours:

| Colour | Meaning |
|---|---|
| Light blue | Wind |
| Green | Air that rises along a slope facing the wind |
| Gold columns, with a sign | Thermals, and how fast they rise |
| Dark blue | Air that sinks |
| Red coils, with a sign | Rotors behind the relief. Keep away: they fold the wing |

On the left of the main menu, the wing, the harness and the pilot show in 3D. Change them with the arrows below, and drag the model to turn it.

| Wing | For |
|---|---|
| School EN-A | First flights: slow to react, folds less and reopens by itself, shorter glide |
| EN-B, light or standard | Everyday flying, between the two others. Both fly the same |
| Cross-country EN-C | Routes: quick to turn, fast, longer glide. Folds sooner and more, needs the brakes to reopen quickly, and comes out of a spiral later |

The wings are generic. They copy no commercial product, and their values are estimates. An EN-A forgives more here, but no wing is safe in a rotor: behind the relief in wind, all of them collapse.

Your choices are kept in `WindSimUE\Saved\WindSim\settings.json`. **R** on a menu page gives the default values and keeps the language. Deleting the file resets everything.

## 9. When something goes wrong

| Problem | Try |
|---|---|
| The game opens on the screen, not in the headset | Start it with `LANCER-EN-VR.bat`, after Link is running in the headset |
| Still nothing in the headset | In Link, check that Meta is the active OpenXR runtime, then restart Link and the game |
| VR stops after a few minutes | Use a USB cable instead of Air Link. Turn a VPN off. Close programs that use the graphics card |
| The picture stutters | Close other programs. In VR, stay at 72 Hz. Choose a day without clouds |
| The wing does not rise or falls back | Look at the compass on the page of the site: the wind must come from the front |
| The game is in the wrong language | In the main menu, change *Langue / Language* |
| The game starts straight on the launch | In the main menu, set *At start-up* to *Map and menu* |
| A site does not download | Check the connection and the free space (about 1.5 GB), then press the button again |
| Windows reports a missing file | Run the installer again |
| The game crashes | Send `WindSimUE\Saved\Logs\WindSimUE.log` and the folder `WindSimUE\Saved\Crashes`. They can contain the name of your Windows account and PC |

## 10. Tell us what you think

- **In the game:** flight menu, *Give my opinion*. Seven short questions, saved with the trace of your flight in `WindSimUE\Saved\WindSim\feedback`. Nothing is sent by itself: you choose to send the folder.
- **Testers** fill in `COMPTE-RENDU.txt` in the folder of the game and return it to the maintainer.
- **On GitHub:** a [flight feel report or a bug report](https://github.com/Aiuj/free-flight-lab/issues/new/choose), once the repository is public.

What helps most is what does not feel like a real wing, a real thermal or a site you know.
