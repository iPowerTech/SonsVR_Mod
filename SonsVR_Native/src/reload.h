#pragma once

// What the left hand does with the weapon in the right one. It holds long guns at the front, works the slide, the bolt
// or the pump, takes ammunition from the belt and pushes it in, winds the crank of the crossbow, lays arrows on the
// string of bows and draws it. The hand that is drawn stays on the part it has taken for as long as the grip is closed.
// The hand that does this is always the left one: the game holds every weapon in the right one.

#include "aim.h"
#include "xr_runtime.h"

namespace sonsvr::reload {

bool install();

void button();                     // drops the magazine, opens or closes the cylinder
bool grab(const xr::Frame& frame); // the left grip closed: whether it took ammunition or a part of the weapon
void update(const xr::Frame& frame, bool gripHeld);
void shot();         // the weapon has just been fired
bool inHand();   // a weapon that is worked by hand is held
bool supports(); // the left hand holds the gun too
bool handBusy();     // the left hand has ammunition or a part of the weapon
bool apart(il2cpp::Object* transform); // belongs to a magazine that is out of the gun
bool blocksTrigger(); // the weapon is not ready, or is not shot with the trigger
bool armed();         // loaded, worked and shot with the trigger
bool drawing();       // the string of a bow is held
bool draws();         // and the game is to be told to draw it
bool arrowAway();     // the arrow is not where it belongs on the bow

// The direction of the barrel when the left hand holds the weapon as well. `across` goes from the right controller to
// the left one.
Quat steadied(Quat barrel, Vec3 across);

// Puts the left hand on what it holds. False when it is free. `barrel` is where the weapon is going to be.
bool attach(const Pose& barrel, aim::Hand& left);

// Moves the parts of the weapon, once the arms and the weapon have been placed.
void placed(const aim::Hand& left);

} // namespace sonsvr::reload
