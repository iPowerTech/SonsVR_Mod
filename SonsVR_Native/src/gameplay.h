#pragma once

// Motion controllers to the gamepad the game supports, for everything the player does outside of menus.
// labels.cpp names the buttons accordingly: keep the two in step.

#include "xr_runtime.h"

namespace sonsvr::gameplay {

enum class Mode {
    Play,
    Backpack, // the hand with the beam acts on what the beam is on
    Bag,      // the quick select bag, in the right hand: the left one touches an item and closes its grip
    Notebook, // a trigger chooses, like a grip
};

int mainHand(); // 1 right, 0 left: the one that attacks, takes and turns

void update(const xr::Frame& frame, Mode mode, float dt);
void stop(); // lets go of everything; also call while a menu is open
// While a menu is open, once in every frame without update. Keyboard, because the beams are a mouse and the
// game would jump between its two sets of labels.
void menuButtons(const xr::Frame& frame, bool active);

// The grip of the other hand hands the stick of the main one over to the piece being built.
bool stickIsBuilding(const xr::Frame& frame);
bool bagInHand(); // the quick select bag
bool inBackpack();
bool playing(); // none of the above, the notebook or a menu
bool running(); // asked for with the right stick, lasts until the left one is let go

} // namespace sonsvr::gameplay
