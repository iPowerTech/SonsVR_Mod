#pragma once

// Makes what the hands hold solid. The game moves it with the hand and through everything. Here the hand is led
// along what the item touches: it stops at a wall, slides along it, and pushes loose objects.

#include "unity.h"

namespace sonsvr::solid {

// `side` is 0 for the left hand, 1 for the right. `wanted` is where the controller has the hand bone, `bone` the transform of that bone as animated by the game.
// Returns where the hand can be. Once for each hand and frame.
Pose hold(int side, const Pose& wanted, il2cpp::Object* bone, il2cpp::Object* player);

void letGo(int side); // nothing is held; the next call starts afresh

} // namespace sonsvr::solid
