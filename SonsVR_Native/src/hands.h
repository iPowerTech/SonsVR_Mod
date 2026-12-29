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
bool stick();     // a plain stick, which is also a building piece
bool tool();      // one whose work is an animation of the game: chainsaw, shovel, pickaxe

// Where the left hand may hold the melee weapon of the right one as well: nowhere, only behind the right hand because
// the blade begins in front of it, or anywhere on the shaft.
enum class SecondHand { None, Behind, Anywhere };
SecondHand secondHand();
il2cpp::Object* meleeController(); // of the melee weapon in use, null without one
bool inVehicle(); // the golf cart

// A blade only hits while an animation of the game says so. Here it does while it is moved fast enough, and the
// game never gets to play the animation.
void strike(bool on);
bool striking();                // fast enough right now
const il2cpp::Object* itemIn(int hand); // whatever the left (0) or right (1) one holds, only to compare
void attackAsked(); // the game was told to attack after all, let its animation hit

// What cannot be put away: logs and big stones, or a body.
struct Load {
    int amount = 0;
    bool body = false;
    bool operator==(const Load&) const = default;
    bool moreThan(const Load& before) const {
        return amount > before.amount || (body && !before.body);
    }
};
Load carried();

// The right hand holds something that came there after this time. The game also takes out again what was held before:
// `before` is its kind, as told by kindHeld().
bool holdsNew(double since, const il2cpp::Object* before);
const il2cpp::Object* kindHeld(); // in the right hand, null when it is empty, only to compare
bool canStore(); // what the right hand holds goes into the backpack, unlike a big stone
bool axe();      // what the right hand holds cuts wood
bool canDrop(); // what the right hand holds may lie on the ground
void drop(Vec3 speed); // from the palm, with the speed the hand had when it opened
bool busy();    // with an animation of the game, which puts nothing away meanwhile

} // namespace sonsvr::hands
