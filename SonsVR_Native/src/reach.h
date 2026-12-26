#pragma once

// Taking things in the world by touching them. The game offers what lies ahead of the eyes. What a hand touches comes
// before that, wherever the player looks, and the grip of that hand takes it.

#include "aim.h"

namespace sonsvr::reach {

bool install();

// Every frame, once the arms have been placed.
void placed(const aim::Hand (&hands)[2]);

// What the game offers now is what this hand touches.
bool touching(int side);

// Where the palm is in the world. Leaves the place alone when that is not known.
void palm(int side, Vec3& place);
Vec3 speed(int side); // of the palm in the world, metres per second

} // namespace sonsvr::reach
