#pragma once

// What the character has in its hands, and what the game offers to do with the thing in front of it. The grip
// means something different in each case.

#include "unity.h"

namespace sonsvr::hands {

bool install();

// The prompts on screen right now, by the kind of press the game expects.
struct Offer {
    bool tap = false;  // take, interact
    bool hold = false; // use, open: for half a second
    bool own = false;  // the length matters or is up to the player: sleep, revive, confirm, boost
    bool attack = false; // on the attack button: something else than hitting
};
Offer offered();

bool weapon();    // something to attack or aim with is in the right hand
bool blade();     // one that hits by touching: axes, clubs, knives, spears
bool spear();     // a blade that can also be thrown
bool tool();      // one whose work is an animation of the game: chainsaw, shovel, pickaxe
bool inVehicle(); // the golf cart

// A blade only hits while an animation of the game says so. Here it does while it is moved fast enough, and the
// game never gets to play the animation.
void strike(bool on);
bool striking();                // fast enough right now
const il2cpp::Object* itemIn(int hand); // whatever the left (0) or right (1) one holds, only to compare
void attackAsked(); // the game was told to attack after all, let its animation hit

// What is carried besides weapons: logs and stones, a body, or an item in the right hand.
struct Load {
    int amount = 0;
    bool body = false;
    const il2cpp::Object* item = nullptr; // only compared
    bool operator==(const Load&) const = default;
    bool moreThan(const Load& before) const {
        return amount > before.amount || (body && !before.body) || (item != nullptr && item != before.item);
    }
};
Load carried();

} // namespace sonsvr::hands
