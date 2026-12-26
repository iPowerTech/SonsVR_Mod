#pragma once

// The fingers. The animations of the game only know the hand around a weapon, or idle. Here they close around what the
// left hand has taken from the belt or holds on to, and those of an empty hand follow the trigger and the grip.

#include "unity.h"

namespace sonsvr::grasp {

struct Grip {
    Vec3 at;           // the middle of what is held, seen from the bone of the hand
    float thumb[3];    // degrees by which each joint is bent more than in an open hand, from the palm to the tip
    float index[3];
    float others[3];   // the three remaining fingers
};

// What an empty hand is told by its controller, from 0 to 1. `empty` is false while the game has something in it.
void controls(int side, bool empty, float trigger, float squeeze);

// Every frame for each hand, once the arms have been placed. Without a grip a `free` hand follows its controller, if it
// is empty, and any other one is left to the game. With `like`, the bone of the other hand, the fingers close the way
// the game closes those.
void close(int side, il2cpp::Object* hand, const Grip* grip, bool free, il2cpp::Object* like = nullptr);

// The middle of what the first two fingers of a hand are closed around, seen from its bone. False while they are open.
bool around(int side, il2cpp::Object* hand, Vec3& middle);

} // namespace sonsvr::grasp
