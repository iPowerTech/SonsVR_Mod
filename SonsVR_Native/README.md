# SonsVR native

A native rewrite of the VR mod: one C++ DLL, OpenXR, no MelonLoader, no Il2CppInterop, no
`SonsSteamVR_IL2CPP.dll`. The C# mod in `../SonsVR_Mod` stays as the reference.

**Status:** every feature of the C# mod has a native counterpart. Tried in the game with a simulated
headset: menus, loading screen, view, arms, snap turning, walking, running, jumping, crouching, backpack
(pointing, taking, opening the emergency pack), notebook, quick select bag, GPS, lighter, orders to Kelvin,
felling a tree with real swings, opening crates, carrying a log, putting a tool away, shooting, reloading by
hand, throwing by gesture, two-handed melee, height calibration, placing and rotating pieces by hand, pause menu,
settings panel, left-handed layout, recentring. Written but not tried: sleeping, dismantling, walls of several
points, structures on trees, radio, smooth turning, vehicles, cutscenes, sliders of the settings panel. Notebook,
GPS and lighter only exist once the emergency pack has been opened.

One start out of eight on the real runtime logged no frame timings for over 20 seconds after the
controllers were found. It may have been a hang; it did not happen again and the cause is not known.

## Why the C# mod is slow

It adds two eye cameras next to the camera of the game, so HDRP prepares three cameras per frame. The
log says so: `Rendering 3 cameras: MainCameraFP, VRLeftEye, VRRightEye`. With every graphics option on
low and an RTX 4090, frames still take 20 to 25 ms. The code of the mod itself accounts for about
1.4 ms of that in play. In some stretches of the log it reaches 6 to 7 ms, almost all of it in the
`rig` section; menus being open is the likely cause, but that was not confirmed.

Replacing the SteamVR library alone would therefore change nothing. The number of cameras is the
problem.

## How this one renders

No camera is added. HDRP expands every camera into a list of passes in `XRLayout.AddCamera`, and that
call is hooked: the camera of the player gets two passes, one per eye, and no flat pass.

- Both passes carry the same `cullingPassId`. `HDRenderPipeline.PrepareAndCullCamera` then reuses the
  culling result of the first eye for the second. This was read in the machine code of the shipped
  `GameAssembly.dll`, not assumed from the HDRP sources.
- The culling volume covers both eyes, canted displays included (`combineEyes` in `xr_math.h`).
- The game window shows a copy of the left eye.
- Overlay canvases and UI Toolkit screens go through no camera. They are drawn into a texture with
  `ScriptableRenderContext.DrawUIOverlay` and submitted as an OpenXR quad layer (`src/panel.*`).

Single pass stereo is ruled out: 383 shaders from `globalgamemanagers.assets` and `resources.assets`
were inspected and none was compiled with a stereo variant. Each eye still has its own draw calls.

- `XRPassCreateInfo.cullingParameters` must also hold the view and projection of the eye as its stereo
  matrices. The pipeline takes the planes of the view from there, and the tessellation shaders discard
  what is outside: without them terrain and water are missing.

Measured in the forest on an RTX 4090 with the simulated headset at 1200x1200 per eye: 16.7 ms per frame
in stereo, 14.2 ms flat, the graphics card half idle. The game itself takes 10 ms on the main thread in
both cases, so that is the limit now, not the second eye.

## What was not carried over as it was

| C# mod | Here |
|---|---|
| Keys sent to Windows, always 0.1 s long, so that everything the game wants held never worked | A gamepad in the input system of the engine, held as long as the button is; works without focus |
| Hands placed after the animation, one frame late | Placed right before the arm solver, with predicted poses |
| Shoulder gestures compared tracking with world coordinates | Measured from the head |
| Backpack: cursor object moved, controller switched off after 3 s, `E` pressed blindly after 1 s | The game takes its pointing ray from the controller (`CameraMouseEvents.RayOverride`); the hint is closed with a grip. Items far from the cursor of the game have no collider, so their reach is raised |
| Ground under the backpack probed every frame | Probed when the game places the backpack |
| Pipeline effects switched off for good | Masked while a stereo frame is drawn |
| Settings drawn with game objects | A picture on a layer of its own |
| Frame limit of the game left on | Lifted in `DisplaySettings.SetTargetFrameRate`, which every limit goes through |

The watchdog and the dumps of cameras, skeleton and interface were development tools and are not here.

## Controls

The controllers drive a gamepad that the mod adds to the game, so every action has the timing the game
gives it: a short press of X goes back, a long one saves next to a shelter. Where the game shows a key or
a button, the name in the first column is shown instead (`src/labels.cpp`). The same list is in the headset,
on the page Controllers of the settings.

| Label | Input | Gamepad | Action |
|---|---|---|---|
| LS | Left stick | Left stick | Walk |
| RS | Right stick | Stick presses | Turn; up runs until the left stick is let go, down crouches |
| RT | Right trigger | Right trigger | Shoot, throw, punch, use a tool. Nothing with a blade, unless the game shows a prompt for it |
| RG | Right grip | South | One pull takes, uses, opens. Held: aims a weapon, or carries what it took and drops it when let go |
| LT | Left trigger | Left trigger | Second action: block, aim, place mode, reverse |
| A | A | North | Jump, skip |
| B | B | West | Reload, place; held: dismantle. In the backpack also clothes and items |
| X | X | East | Back, drop; held next to a shelter: save. Closes the backpack |
| Y | Y | D-pad down | Backpack; held: quick select |
| R3 | Right stick pressed | D-pad left | Lighter |
| L3 | Left stick pressed | D-pad right | Utility; held 0.6 s: pause menu. The menu button pauses too |
| LG+B | Left grip and B | Select | Third action of what is held, zoom of the GPS |
| LG+RS | Left grip and right stick | Shoulders | Rotate the piece being built |
| RG+SH | Right grip on right, left shoulder | D-pad up, `T` | Notebook, radio |
| LG+SH | Left grip on right shoulder | `M` | GPS |
| | Both hands up fast | North | Jump |
| | Weapon moved fast | | A blade hits what it touches. With empty hands: punch |
| R3+L3 | Both sticks pressed, or Insert | | Settings |
| | `F7`, `F8` | | Stereo on and off, recentre (recentring in SteamVR does the same) |

What a pull of the grip does depends on the prompt on screen (`src/hands.*`): the game wants a short press
for some actions and a long one for others, and one pull serves both. Sleeping, reviving and resetting a
trap still have to be held. A weapon is aimed once the pull is over.

Blades (axes, clubs, knives, spears) have no attack button and no animation: the weapon stays with the
controller, and what it touches while its tip is faster than 3 m/s is hit. Turning the wrist counts. The game
normally switches the colliders of a weapon on for a part of its animation; here the speed does it
(`hands::strike`), and what the blade was already touching at that moment does not count. A swing costs the
stamina the game asks for one. Not carried over: charged attacks and the smash on the ground, which only exist
as animations. Chainsaw, shovel and pickaxe are worked with the trigger. Stones, grenades, molotovs and spears are
aimed by looking while the grip is held, and thrown by opening it during a swing or with the trigger.

What the hands hold is solid (`src/solid.*`, `SolidWeapons`), a stick or a gun like an axe: it stops at trees, rocks,
buildings and the ground, slides along them, and pushes loose things. The hand stays with the weapon. After 50 cm between weapon and controller it
goes through. Its shape is taken from the box around the visible model, the only thing the build lets us read; the
colliders the game hits with are much larger. A blow may sink in 5 cm, so that the game notices it. Creatures do
not stop it. Logs, planks and stones carried in both arms are solid too (`src/carry.*`).

`LeftHanded` mirrors everything, labels included. The character still holds its tools in the right hand, so
blades follow the right controller all the same.

In menus a trigger clicks, a grip confirms, X, the menu button or L3 held goes back, the stick scrolls, and
moves the pointer when the beam is off the panel. The trigger of the other hand takes the beam over.

In the backpack the hand with the beam does everything: its trigger takes the item, its grip opens it or puts it on
the mat, and its lower button (A or X) drops it or clears the mat, and closes the backpack when there is neither.
The first press of any of these on the other hand only moves the beam there. The labels follow the beam. The notebook is held in the right hand, so the beam comes from the left
one while it is out, and any trigger or grip chooses.

The quick select bag hangs from the right hand and has no beam: the left hand touches an item, which gets an
outline, and closing the left grip takes it. A hand that was already closed takes nothing. The right grip does
nothing meanwhile. This is the same for left-handed players. The game still selects with a ray; it is given one
that goes through what the hand touches (`inventory::reach`).

## Layout

| File | Job |
|---|---|
| `src/dllmain.cpp` | Loads as `winhttp.dll`, forwards the real one, gets control when IL2CPP starts |
| `src/il2cpp_api.*` | Finds classes, methods and fields by name and signature |
| `src/unity.*` | The engine and HDRP members in use |
| `src/stereo.*` | The frame: render hooks, eye passes, culling, desktop mirror, profiler |
| `src/effects.*` | Pipeline settings that hold for a stereo frame |
| `src/player.*` | Viewpoint, turning, body, arms |
| `src/inventory.*` | Backpack and pointing at things in the world |
| `src/gameplay.*` | Controllers to gamepad |
| `src/solid.*` | Keeps what the hands hold out of what it touches |
| `src/carry.*` | Logs, planks and stones on both arms |
| `src/building.*` | Pieces and structures placed where the hand points |
| `src/aim.*` | Shots along the barrel |
| `src/reload.*`, `src/bends.h` | Reloading by hand, bows and the crossbow |
| `src/throwing.*` | Throwing by gesture |
| `src/two_hands.*` | The left hand on the shaft of melee weapons |
| `src/reach.*` | Taking things by touch |
| `src/grasp.*` | Fingers |
| `src/haptics.*` | Vibration |
| `src/height.*` | Height calibration |
| `src/dark_edges.*` | Darkened edges while moving |
| `src/cheats.*` | Values that do not run down |
| `src/hands.*` | Prompts on screen, what the character holds, when a weapon hits |
| `src/labels.*` | Names of the controller buttons in place of keys |
| `src/input.*` | Gamepad, keyboard and mouse events for the engine |
| `src/hook.*` | Puts functions of the mod in front of those of the game |
| `src/pointer.*` | Beams on menus |
| `src/settings_panel.*` | Settings and help for the controllers in the headset |
| `src/picture.*`, `src/resources.rc` | Picture of the controllers, built into the DLL |
| `src/config.*` | `SonsVR.ini`, table of all settings |
| `src/simulator.*` | Headset driven by a text file, for tests |
| `src/panel.*` | Menus and HUD as a panel, cursor position |
| `src/xr_runtime.*` | OpenXR instance, session, frame loop, submission |
| `src/xr_math.h` | OpenXR to Unity conversions, shared frustum |

OpenXR calls that touch Direct3D run on the render thread of Unity. Waiting and tracking run on the
main thread, immediately before rendering, so the head pose is as fresh as it can be.

## Building

Visual Studio 2022 with C++, CMake 3.24 or later. MinHook and the OpenXR loader are downloaded on the
first configure.

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config RelWithDebInfo
build\RelWithDebInfo\math_test.exe
build\RelWithDebInfo\resolve_test.exe "D:\Games\Sons Of The Forest"
```

`resolve_test` starts the IL2CPP runtime of an installed game without the game, and checks that every
member the mod needs is there with the expected signature. Run it after each game update.

## Installing

Copy `winhttp.dll` and `SonsVR.ini` next to `SonsOfTheForest.exe`. MelonLoader must be out of the way:
while its `version.dll` is in the folder this mod stays off and says so in the log. Renaming
`version.dll` is enough, and renaming it back restores the C# mod.

To try the mod without a headset, set the environment variable `SONSVR_SIMULATOR` to the path of a text
file and start the game. The file moves the head, the hands and the buttons while the game runs, and can
save what an eye and the panels show; `src/simulator.h` lists the commands. With `SONSVR_SIMULATOR_HEADSET`
set too, a real headset shows the picture and only pose and controllers come from the file.

The log is `SonsVR.log`, next to the game.

## What is left

1. Confirm in a headset: arms, beams, backpack, settings, cutscenes.
2. Performance. The main thread is the limit. Measured standing still in one save on a Ryzen 9 5950X: about
   6 ms game logic, physics and animation, about 6 ms drawing for two eyes against 4.3 ms flat. The code of the
   mod itself is about 1 % of it. The engine woke up 31 worker threads for tiny jobs; six (`JobWorkers`) took a
   frame on the headset from 13.5 to about 12.4 ms. Tying the game to half of the processor gained nothing.
   Not tried: hidden area mesh, shadow cost per eye.
