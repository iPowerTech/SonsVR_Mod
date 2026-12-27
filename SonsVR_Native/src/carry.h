#pragma once

// Logs, planks and stones carried in both arms. The game hangs them on the right hand. Here they lie on both: the hands
// tell which way they point and how high they are, and what stands in the way stops them together with the hands.

#include "aim.h"

namespace sonsvr::carry {

// Before the arms are placed: where the load goes. Takes the hands along when it is stopped.
void steady(aim::Hand (&hands)[2], const Pose& head, il2cpp::Object* player);

void placed();  // once the arms have been placed: puts it there
void putBack(); // where the animations of the game expect it, before the next frame
bool holding(); // it lies on both hands

} // namespace sonsvr::carry
