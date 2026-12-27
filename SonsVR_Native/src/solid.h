#pragma once

// Makes what the hands hold solid. The game moves it with the hand and through everything. Here the hand is led
// along what the item touches: it stops at a wall, slides along it, and pushes loose objects.

#include "unity.h"

namespace sonsvr::solid {

// `side` is 0 for the left hand, 1 for the right. `wanted` is where the controller has the hand bone, `bone` the transform of that bone as animated by the game.
// Returns where the hand can be. Once for each hand and frame.
Pose hold(int side, const Pose& wanted, il2cpp::Object* bone, il2cpp::Object* player);

// The same for a load on both arms: `root` is the object of the game that all of it hangs on, `wanted` where that goes.
constexpr int kCarried = 2; // for letGo()
Pose carry(const Pose& wanted, il2cpp::Object* root, il2cpp::Object* player);

// The long thin part of what the right hand holds, seen from its bone: from the near end to the far one.
struct Shaft {
    Vec3 butt, head;
};
bool shaft(Shaft& shaft); // false without one

void letGo(int side); // nothing is held; the next call starts afresh

} // namespace sonsvr::solid
