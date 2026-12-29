# Sons of the Forest VR Mod (Unofficial)

> Full VR for *Sons of the Forest* on PC, through SteamVR. The game has no VR mode; this adds one.

**Version 0.2.0-alpha: rewritten from scratch, fully native.** The mod is now a single C++ DLL that
talks to the game and to **OpenXR** directly. It uses **no mod loader**: no MelonLoader, no
Il2CppInterop, no SteamVR plugin. There is nothing to download and nothing to generate on the first
run. No game file is replaced, and existing saves keep working.

---

## Features

### Hands and weapons

- **Melee without animations.** Axes, clubs, knives and spears follow the controller and hit what they
  touch when they are swung, as in a native VR game. Touching something slowly does nothing.
- **Solid items, in both hands.** Weapons, sticks, the flashlight and anything else in hand stop at
  trees, crates and the ground, slide along them and push loose objects.
- **Logs, planks and stones on both arms.** They lie on the two hands, turn with them and stop at what is
  in the way.
- **Building where the hand points.** Loose pieces and the structures of the book go where the right hand points,
  or both hands while they carry a load. With an axe or a chainsaw the look goes on choosing the place.
  A stick is planted with the right trigger while the grip holds it; the left trigger switches between fire and post.
- **Grip that takes, holds and drops.** One pull takes, uses or opens. Held, it aims a weapon or
  carries what it took, and letting go drops it.
- **Punches** with empty hands, by moving the fist.
- **Two-handed melee.** The left grip near the shaft takes hold of axes, clubs, spears and the katana, and
  the weapon follows both hands.
- **Throwing by gesture.** Hold the right grip and look where a stone, grenade, molotov or spear is to land: the
  game draws its path. Swing the arm and open the grip during the swing to send it along that path. Opening the grip
  with the arm at rest keeps it in the hand. The trigger throws along the same path without a swing.
- **Aiming along the barrel**, with two hands on long guns.
- **Reloading by hand.** B drops the magazine, the belt gives a new one, and the left hand works the slide,
  pump, bolt, crank or bow string. It can be switched off.
- **Taking things by touch.** What a hand touches is offered first, and the grip of that hand takes it. Kept closed, the
  grip holds the thing, and opening it lets it fall from the hand. After a short pull it goes into the backpack.
- **Fingers that follow the trigger and the grip** when the hand is empty.
- **Vibration** for shots, blows, contacts and reloading, with adjustable strength.

### Backpack

- **One hand does everything.** The hand with the laser takes, opens, combines and drops with its own
  trigger, grip and button. Pressing a button on the other hand moves the laser there.
- **Quick bag without a laser.** The bag hangs from the right hand; reach for an item with the left
  hand and close the grip to take it.

### Controls

- **Layout close to native VR games.** See [Controls](#controls).
- **Button names of the VR controllers on screen**, such as `RG` or `Y`. They follow the hand in use.
- **Left-handed layout** that mirrors everything, names included.
- **Shoulder gestures** for the notebook, the radio and the GPS.
- **Controllers page** in the settings, with a picture of the controllers and what each button does.
- **Cheats page** in the settings: endless ammunition, health, stamina, food, water and rest.

### View and performance

- **One camera draws both eyes**, so the engine prepares the scene once.
- **No frame limit**: the headset sets the pace.
- **Recentring from SteamVR** moves the world and the menus together.
- **Worker threads kept to a few**, which saves main thread time on processors with many cores.
- **Head tracking with position**, and correct projection on canted displays such as the Quest 3.
- **Arms that follow the controllers**, with forearms that turn with the hand, and a body that turns when the
  player really turns.
- **Menus, HUD and loading screens in the room**, with a laser pointer.
- **Settings panel in the headset**, and one eye shown on the monitor.

### Comfort

- **Height calibration**, standing or seated. Press both sticks, choose Calibrate, look ahead, spread the arms as in the
  picture and keep the right stick pressed.
- **Real crouching**: the character crouches when the player does. It can be switched off.
- **Seated play**, where only the stick crouches.
- **Darkened edges** while a stick moves or turns the player, with adjustable strength.
- **Snap or smooth turning.**

---

## Controls

Triggers are T, grips are G, sticks are S, with L or R for the hand. These are the names shown in the game.

| Label | Input | Action |
|---|---|---|
| LS | Left stick | Walk |
| RS | Right stick | Turn; up runs, down crouches |
| RT | Right trigger | Shoot, throw, punch, use a tool, place a piece |
| RG | Right grip | Short pull: take into the backpack, use, open. Held: aim, or hold what was taken; let go to drop it |
| LT | Left trigger | Second action: block, aim, place mode |
| A | A | Jump, skip |
| B | B | Reload, place; held: dismantle |
| X | X | Back; held next to a shelter: save |
| Y | Y | Backpack; held: quick bag |
| R3 | Right stick pressed | Lighter |
| L3 | Left stick pressed | Utility; held: pause menu |
| LG+B | Left grip and B | Third action of what is held, zoom of the GPS |
| LG+RS | Left grip and right stick | Rotate the piece being built |
| RG+SH | Right grip on the right shoulder | Notebook |
| RG+SH | Right grip on the left shoulder | Radio |
| LG+SH | Left grip on the right shoulder | GPS |
| R3+L3 | Both sticks pressed | Mod settings |
| | Weapon swung | Melee hit |
| | RG held to aim by looking, let go while the arm swings | Throw |
| | LG near the shaft | Second hand on a melee weapon |
| | Both hands raised fast | Jump |

**In the backpack**, with the hand that has the laser: trigger takes or equips, grip opens an item or puts
it on the mat, A (right) or X (left) drops it, or closes the backpack when it points at nothing.

**In menus** a trigger clicks, a grip confirms, X goes back and the stick scrolls. The trigger of the other
hand takes the laser over.

On the keyboard, `Insert` opens the settings, `F7` switches stereo on and off, `F8` recentres.

---

## Requirements

- *Sons of the Forest* on Steam, PC
- A headset that works with SteamVR, with SteamVR as the OpenXR runtime

---

## Installation

1. Close the game.
2. Run `SONS_VR_v0.2.0-alpha_oneclick.exe` from the
   [releases](https://github.com/iPowerTech/SonsVR_Mod/releases) and choose the folder of the game.
3. Start SteamVR, then the game.

By hand instead: copy `winhttp.dll` and `SonsVR.ini` next to `SonsOfTheForest.exe`.

**If MelonLoader is installed.** This mod and MelonLoader cannot run together.
The installer switches MelonLoader off by renaming its `version.dll` to `version.dll.off`, and deletes
nothing. By hand, rename it yourself: while it is there, this mod stays off.

**Removing it.** Uninstall it from the Windows settings, or delete `winhttp.dll`. To go back to
MelonLoader, give `version.dll` its name back.

---

## Settings

Most settings are on the panel in the headset: press both sticks. All of them are in `SonsVR.ini` next to
the game, each with a description. Installing a newer version keeps that file.

| Setting | Default | What it does |
|---|---|---|
| `RenderScale` | `0.70` | Multiplier on the resolution the headset asks for. Lower is faster and softer. |
| `FovWidth`, `FovHeight` | `0.90`, `0.86` | Part of the field of view that is drawn. |
| `LeftHanded` | `0` | Mirrored layout. |
| `SolidWeapons` | `1` | What the hands hold stops at what it touches. |
| `BuildByHand` | `1` | Pieces are built where the hand points; `0`: where the player looks. |
| `ManualReload` | `1` | Weapons are reloaded by hand; `0`: with the animation of the game. |
| `Vibration` | `1` | Strength of the vibration, from `0` to `1`. |
| `PhysicalCrouch` | `1` | The character crouches when the player does. |
| `PlaySeated` | `0` | Only the stick crouches. |
| `DarkEdges` | `0.5` | Darkened edges while moving, from `0` to `1`. |
| `SmoothTurn` | `0` | Smooth turning instead of steps. |
| `EyeHeight` | `0.19` | Raises the viewpoint, in metres. |
| `VolumetricsOff` | `0` | Fog and clouds off, for speed. |
| `JobWorkers` | `6` | Worker threads of the engine. `0` leaves it to the game. |

If something goes wrong, `SonsVR.log` next to the game says what the mod did.

---

## Building

Visual Studio 2022 with C++ and CMake 3.24 or later.

```
cd SonsVR_Native
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config RelWithDebInfo
```

[SonsVR_Native/README.md](SonsVR_Native/README.md) describes how it works, the source files, the tests and
the simulated headset. `SonsVR_Mod/` holds the C# version, which is no longer developed.

---

## Known limitations

- **The processor is the limit.** The game needs about 10 ms per frame on its main thread by itself, so
  lowering the resolution helps less than expected.
- **Creatures do not stop a weapon** or a load.
- **No charged attacks and no smash on the ground**: they only exist as animations.
- **The character holds its tools in the right hand**, with the left-handed layout too.
- **Less tested:** vehicles, cutscenes, sleeping, firearms and spears against obstacles. When building: walls of
  several points, structures on trees and dismantling.
- **A game update can switch the mod off.** It checks what it needs at the start and stays off if
  something is missing; the game then runs as usual.
- **No official VR support.** All of this is injected into a game that has no VR mode.

---

## Credits

**Author:** [iPowerTech (AnthonyMauri)](https://github.com/iPowerTech)

Built with [MinHook](https://github.com/TsudaKageyu/minhook) and the
[OpenXR SDK](https://github.com/KhronosGroup/OpenXR-SDK). Thanks to the Sons of the Forest modding community.

---

## License

Copyright (C) 2025 Antonio Mauriello

This program is free software: you can redistribute it and/or modify it under the terms of the GNU
General Public License as published by the Free Software Foundation, version 2 of the License.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
General Public License for more details.

You should have received a copy of the GNU General Public License along with this program. If not,
see <https://www.gnu.org/licenses/gpl-2.0.html>.

*Sons of the Forest* is a trademark of Endnight Games Ltd. This mod is **not affiliated** with
Endnight Games, Steam, or Valve Corporation.
