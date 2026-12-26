#pragma once

// Throwing with the arm. The look aims a grenade, a molotov, a stone or a spear while the grip is held, and the game draws
// where it is going to fly. Opening the grip while the arm swings forward sends it along that line, and opening it while
// the arm is slow keeps it in the hand. How the hand moves does not matter for where it goes: a hand that throws cannot
// aim at the same time. The trigger throws along the same line without a swing.

#include "unity.h"
#include "xr_runtime.h"

namespace sonsvr::throwing {

// Once for each frame, with the hand that throws and where the head is turned, both seen from the same space. `free` is
// false while the hands do something else, `aimed` tells whether the player is aiming and `gripped` whether the grip
// does it. False when there is nothing to be thrown. Otherwise `attack` tells whether the game is to hear of the trigger.
bool update(const xr::Hand& hand, Quat head, bool free, bool aimed, bool gripped, bool pulled,
            bool& attack);

bool aiming(); // something is about to be thrown
bool threw(double since); // the arm has thrown something after this time

void look(const Pose& head); // in the world, for each frame
Pose from();                 // where things set out from, and which way

} // namespace sonsvr::throwing
