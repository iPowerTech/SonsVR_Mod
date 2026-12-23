#pragma once

// How the fingers of the left hand close around what it has taken from the belt. The animations of the game only know
// the hand around a weapon, or open.

#include "unity.h"

namespace sonsvr::grasp {

struct Grip {
    Vec3 at;           // the middle of what is held, seen from the bone of the hand
    float thumb[3];    // degrees by which each joint is bent more than in an open hand, from the palm to the tip
    float index[3];
    float others[3];   // the three remaining fingers
};

// Every frame, once the arms have been placed. Null opens the hand again and leaves it to the game.
void close(il2cpp::Object* hand, const Grip* grip);

} // namespace sonsvr::grasp
