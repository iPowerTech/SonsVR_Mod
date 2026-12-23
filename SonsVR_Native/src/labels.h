#pragma once

// The names of the buttons the game shows next to an action, "E" or a picture of a gamepad button. With a
// headset they name what is pressed on the motion controllers.

namespace sonsvr::labels {

bool install();
void update(); // once per frame: rewrites the labels when the beam in the backpack changes hands
void disable(); // no headset in this session: the game shows its own

} // namespace sonsvr::labels
