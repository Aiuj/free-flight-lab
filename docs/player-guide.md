# Player guide

How to install and fly Free Flight Lab on a Windows PC, on the screen or in a VR headset. No programming tool is needed.

> **This is only a simulator, with an educational purpose.** The sites, the air and the wing are estimates. Never rely on it for a flight at a real site. Read the [disclaimer](../DISCLAIMER.md).

The game is in French and in English. On the first start it follows the language of Windows. To change it, use the row *Langue / Language* of the main menu. This guide gives the English labels in *italics*.

## 1. Get the game

Download the alpha from the [releases page](https://github.com/Aiuj/free-flight-lab/releases). It is a trial version with La Romanière and Annecy; Moustiers and Aiguines need a [build from source](setup/building-from-source.md).

To build it yourself, follow [Building from source](setup/building-from-source.md).

## 2. What you need

| | Screen | VR |
|---|---|---|
| System | Windows 10 or 11, 64-bit | Same |
| Graphics card | DirectX 12. Aimed at an RTX 4070, only measured on an RTX 5080 | Same. VR needs more power |
| Disk | About 1.5 GB | Same |
| Controls | Keyboard, or an Xbox-type gamepad | The two Touch controllers |
| Headset | None | Meta Quest 3, connected to the PC with Meta Horizon Link |
| Network | Not needed | Not needed by the game. Air Link uses your Wi-Fi |

- The game does not run on the Quest alone: the PC does the work.
- Other OpenXR headsets have not been tried, and their buttons may not work.
- Tell us how your graphics card does. This table will improve with your reports.

## 3. Install

The game comes as an installer or as a zip. Both hold the same game.

**With the installer** (`FreeFlightLab-<version>-win64-setup.exe`):

1. Run it. It asks for no administrator rights, and installs for your Windows account only, in `%LOCALAPPDATA%\Programs\FreeFlightLab`. Keep a folder where you can write.
2. Windows may say that it protected your PC, because the installer is not signed. If you got it from the releases page, choose **More info**, then **Run anyway**.
3. Start the game from the Start menu: **Free Flight Lab**, or **Free Flight Lab (VR headset)** for VR.

To remove it, open **Settings → Apps** in Windows. Your settings and flights stay in `%LOCALAPPDATA%\Programs\FreeFlightLab\WindSimUE\Saved`: delete that folder if you do not want them. To update, run the newer installer over the old one.

**With the zip:**

1. Unzip the whole folder where you can write, for example in *Documents*. Not in *Program Files*.
2. Nothing else to install.
3. On the first start, Windows may say that it protected your PC, because the program is not signed. If you got the zip from the releases page, choose **More info**, then **Run anyway**.
4. If the firewall asks, refuse. The game does not need the network.

To remove the game, delete the folder. Your settings are in it.

Below, paths such as `WindSimUE\Saved` start in the folder of the game.

## 4. Play on the screen

Double-click **WindSimUE.exe**. The game opens in full screen on the map. **F** switches to a window.

It always opens on the screen this way, even with a headset plugged in.

## 5. Play in VR (Quest 3)

1. Install **Meta Horizon Link** on the PC and connect the Quest 3. A USB 3 Link cable is the most stable. Air Link works over Wi-Fi, best with the PC on Ethernet.
2. In the Link app, under **Settings → General**, make Meta Horizon Link the active **OpenXR Runtime**.
3. Start Link in the headset, so that you see the Link home.
4. On the PC, double-click **LANCER-EN-VR.bat**. It starts the game with the option `-vr`.
5. Put the headset on, sit down, and press **Y** on the left controller to recentre the view.

If your folder has no `LANCER-EN-VR.bat`, make a shortcut to `WindSimUE.exe` and add ` -vr` at the end of its *Target*.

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
5. Press **Y** (left **X** in VR) to see the air and the way to fly, as arrows: magenta to the landing area, violet for the turns that lose height, white for the final.

What happens in short:

| Step | What to do |
|---|---|
| Raise the wing | Hold **I** (gamepad **X**, or both grips in VR) until it is above you |
| Run | Hold **Space** (or push the stick forward) until your feet leave the ground |
| Turn | Pull the brake on the side you want to go, and lean the same way |
| Stay up | Fly along the slope that faces the wind, or circle where the vario beeps |
| Land | Face the wind, hands up, then pull both brakes fully just above the ground |

For an easy start, choose the *Type of day* called *Calm morning*. At *Start*, *In flight* skips the take-off, and *High up* gives room to try manoeuvres.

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
| See the air (thermals, wind, rotors) and the way of a guided flight or route | Y (O adds your track) | | Left X |
| Vario: zoom | F3 | | Click the left stick |
| Vario sound | M | | In the menu |
| Flight menu | Tab | Back or Start | Right B, or left Menu |

- **Big ears:** a short press keeps them folded, the next one opens them. A long press folds them only while you hold it. Add the speed bar and lean at the same time to go down and steer.
- **R** goes back to the take-off. **Esc** goes back in the menus. **In flight, Esc closes the game.**
- The letters are those printed on your keys, on AZERTY and QWERTY.
- In VR, *Brakes* on the page of the site chooses between the triggers and pulling the handles by hand. *Lean* lets you lean with your body. It is off at first.

## 8. Sites, air and wing

| Site | Launches | In the trial folder |
|---|---|---|
| La Romanière – Barres Rouges (Provence) | 1 | Yes |
| Annecy (Planfait, Forclaz, Semnoz, Entrevernes) | 4 | Yes |
| Moustiers (Verdon) | 4 | No, built from source only |
| Aiguines (Verdon) | 4 | No, built from source only |

The panel beside the map sets the wind, hour, month and thermals. *All settings, on the spot* opens the page of the site, which adds the sky, the rotor alert and the fine settings of the air. A compass shows whether the wind suits the launch: green is good, orange is difficult, red is no. *Route* adds a route with beacons, against the clock. With the air shown, arrows lead to the next beacon in magenta and to the others in blue. Turn *Guided flight* off to see them. *Guided flight* turns itself off after your first complete one. *Rotor alert* warns of rotors behind the relief. A real pilot sees none of these aids.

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
| Windows reports a missing file | Unzip the whole folder again. Do not move `WindSimUE.exe` alone |
| The game crashes | Send `WindSimUE\Saved\Logs\WindSimUE.log` and the folder `WindSimUE\Saved\Crashes`. They can contain the name of your Windows account and PC |

## 10. Tell us what you think

- **In the game:** flight menu, *Give my opinion*. Seven short questions, saved with the trace of your flight in `WindSimUE\Saved\WindSim\feedback`. Nothing is sent by itself: you choose to send the folder.
- **Testers** fill in `COMPTE-RENDU.txt` in the folder of the game and return it to the maintainer.
- **On GitHub:** a [flight feel report or a bug report](https://github.com/Aiuj/free-flight-lab/issues/new/choose), once the repository is public.

What helps most is what does not feel like a real wing, a real thermal or a site you know.
