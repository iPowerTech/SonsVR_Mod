#pragma once

// Help for trying things out: ammunition, health, stamina, hunger, thirst and sleep that do not run down. Each has
// its own switch. A value may still rise, by eating or resting for example, and then stays at the new height.

namespace sonsvr::cheats {

bool install();
void update(); // once per frame

} // namespace sonsvr::cheats
