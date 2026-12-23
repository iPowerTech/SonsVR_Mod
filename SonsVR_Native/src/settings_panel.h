#pragma once

// The settings of the mod as a panel in the headset. It is painted by the mod and shown on a surface of
// its own, so it neither needs nor disturbs the interface of the game.

#include "xr_runtime.h"

namespace sonsvr::settings_panel {

// Handles the buttons that open and close it, and the pointer while it is open.
void update(xr::Frame& frame, bool toggleKey);
bool isOpen();
void recentre(); // puts an open panel in front of the head again
bool dragging(); // a value is still changing; expensive settings wait for the end of it

} // namespace sonsvr::settings_panel
