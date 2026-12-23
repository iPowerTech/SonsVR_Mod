#pragma once

// Gamepad, keyboard and mouse as the game sees them. The gamepad exists only inside the engine. Events go straight into the input system of the engine; the
// devices of Windows are never touched, so nothing outside the game can receive them.

#include "xr_math.h"

#include <cstdint>

namespace sonsvr::input {

enum Key : int { // UnityEngine.InputSystem.Key
    kE = 19, kM = 27, kT = 34, kEscape = 60,
};
enum Button : int { // UnityEngine.InputSystem.LowLevel.GamepadButton
    kUp, kDown, kLeft, kRight, kNorth, kEast, kSouth, kWest, kLeftStick, kRightStick, kLeftShoulder, kRightShoulder,
    kStart, kSelect,
};

void hold(Key key, bool down); // for this frame; everything not held is let go by flush
void tap(Key key);             // pressed for a tenth of a second
void hold(Button button, bool down);
void tap(Button button, double milliseconds = 100);
void stick(Vec2 left);                  // for this frame
void triggers(float left, float right); // for this frame
void flush();                  // sends the state of keyboard and gamepad, if it is ours to send
// With a headset on, the focus is often with another window, that of SteamVR for example. The engine would
// then ignore every click.
void keepWithoutFocus(bool keep);

void releaseAll();

// Pixels from the bottom left corner of the window. Buttons: 1 left, 2 right.
void mouse(Vec2 position, uint16_t buttons, float scroll);

} // namespace sonsvr::input
