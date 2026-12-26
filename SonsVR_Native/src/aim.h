#pragma once

// Where shots and throws go. The game sends them from the middle of the view. Here a gun shoots along its own
// barrel, wherever the hand points it, and what is thrown follows the look of the player, see throwing.h.

#include "unity.h"

namespace sonsvr::aim {

bool install();

struct Hand {
    il2cpp::Object* bone = nullptr; // null while there is no arm to place
    Pose wrist;                     // where that bone goes
    Vec3 controller;                // in the palm of the player, in the world
    Pose ray;                       // where the controller points, in the world
    bool tracked = false;
};

// The game holds guns with a bent wrist. This turns the right hand so that the barrel points where its controller
// does, or along both hands while the left one holds the gun too. The hands are as they would be without a gun, before
// the arms are placed.
void hold(Hand& right, const Hand& left);

// Where the gun is going to be with the right hand in this place.
bool heldBy(const Pose& hand, Pose& barrel);

// The right hand once the arms have been placed. Every frame; without it the game aims the way it always did.
void placed(const Hand& hand);

// The controller of the grenade, molotov, stone, flare or bomb in the hand, null without one.
il2cpp::Object* thrownItem();

// Whether the trigger is pulled, for the weapon in the hand.
void trigger(bool pulled);

// The gun, bow or slingshot in the right hand, where it was last placed. False without one.
struct Gun {
    il2cpp::Object *controller = nullptr, *weapon = nullptr;
    Pose barrel;     // in the world, at the muzzle
    Vec3 palm;       // of the hand that is drawn
    Vec3 controllerAt; // where that hand really is
};
bool held(Gun& gun);

} // namespace sonsvr::aim
