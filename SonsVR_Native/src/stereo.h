#pragma once

namespace sonsvr::stereo {

// Hooks the render pipeline so that the game's own camera draws both eyes. Called once, after the
// IL2CPP runtime is up and unity::resolve has succeeded.
bool install();

} // namespace sonsvr::stereo
