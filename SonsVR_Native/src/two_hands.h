#pragma once

// The left hand on the shaft of an axe, a club or a spear. It takes hold wherever its grip closes on the shaft, may
// slide along it, and the weapon then lies along both hands. The right hand keeps deciding how it is turned about its
// own length.

#include "aim.h"
#include "xr_runtime.h"

namespace sonsvr::two_hands {

bool grab();                // the left grip closed: whether it took hold of the weapon
void update(bool gripHeld); // once for each frame
bool holding();

// Turns the right hand so that the weapon points along both. Before the arms are placed.
void steady(aim::Hand& right, const aim::Hand& left);

// Puts the left hand on the shaft. `right` is where the bone of the right hand is going to be. False when it is free.
bool attach(const Pose& right, aim::Hand& left);

// Closes the fingers of the left hand around the shaft, or opens them. Every frame without a gun.
void fingers(il2cpp::Object* leftBone);

// How fast the far end of the weapon moves, in the space of the controllers.
Vec3 headVelocity(const xr::Hand& right, const xr::Hand& left);

} // namespace sonsvr::two_hands
