#pragma once

// Building with the hand. The game puts a piece, a cut or a structure of the book where the player looks. Here it goes
// where the hand points: between both hands with a load on them, else along the right controller.

#include "aim.h"

namespace sonsvr::building {

bool install();

// Every frame, once the arms have been placed.
void placed(const aim::Hand (&hands)[2]);

// A structure of the book is being placed. The game confirms it only with a short press.
bool placing();

} // namespace sonsvr::building
