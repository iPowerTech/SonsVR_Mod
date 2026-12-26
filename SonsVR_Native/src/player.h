#pragma once

// The player inside the world: where the viewpoint stands, which way it faces, and the character that
// goes with it (body, arms, inventory).

#include "unity.h"
#include "xr_runtime.h"

namespace sonsvr::player {

enum class View {
    FirstPerson, // the player is in control
    Inventory,   // the backpack is open; the viewpoint stays where it was
    Other,       // title screen and cutscenes: the game owns the camera
};

bool installHooks();

void bind(il2cpp::Object* camera, View view); // the game looks through another camera now
void recentre();
void centreHead(); // where the head is now becomes the place of the head of the character

struct Situation {
    View view = View::Other;
    bool menu = false;     // a menu of the game is open
    bool settings = false; // the panel of the mod is open
    bool cursor = false;   // in play, but with a cursor for something in the hands: notebook, quick select bag
    bool bag = false;      // it is the bag
    float dt = 0;
};

// Moves everything for this frame and returns where the head is in the world. May add the pointer that
// aims at the inventory to the frame.
Pose place(xr::Frame& frame, il2cpp::Object* camera, const Situation& now);

bool crouching(); // the player has crouched, not just the character

// Gives the character back to the game: stereo is off or the headset is gone.
void letGo();

} // namespace sonsvr::player
