#pragma once

// Pointing at the interface panel with the controllers.
//
// Each controller casts a beam. The one whose trigger was pressed last moves the mouse of the game. The
// events go straight into the input system of the engine: the mouse of Windows is never touched, so
// nothing outside the game can be clicked by accident.

#include "xr_runtime.h"

namespace sonsvr::pointer {

// Call once per frame with the panel already placed. Outside of menus it only lets go of the button.
void update(xr::Frame& frame, bool menu, float dt);

// The parts of it, for other things that are pointed at.
void useHand(int hand);
int activeHand();                         // the one that casts the beam in use
bool chooseHand(const xr::Frame& frame); // true while its trigger clicks
void ignoreHeldTriggers();                // until they are let go
bool aim(const xr::Frame& frame, xr::Pointers& out, const Pose& panel, float width, float height, Vec2& at);

} // namespace sonsvr::pointer
