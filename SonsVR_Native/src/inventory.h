#pragma once

// The backpack. The game lays its contents out on the ground and looks for the item under the cursor with
// a ray from its camera. It can also take that ray from any object it is given, a leftover of the VR
// support of its predecessor, and that is all it takes to point at things with a controller.

#include "unity.h"
#include "xr_runtime.h"

namespace sonsvr::inventory {

bool install(); // the hook

// `toWorld` maps the tracking space into the world.
void update(xr::Frame& frame, il2cpp::Object* camera, il2cpp::Object* player, const Pose& toWorld, const Pose& head);
void close(); // puts everything back; cheap when nothing is open

bool busy(); // the beam is on an item or there is something on the mat

il2cpp::Object* pack(); // transform of the layout, null while it is not known

// Makes the game look for things to point at along this ray instead of through the mouse. Also serves the
// book, which is an object in the world as well. Null when the camera has no such ray.
il2cpp::Object* castFrom(il2cpp::Object* camera, const Pose& ray);
void castFromMouse(); // hands the ray back

// The same for the notebook, with a visible beam. It is held in the right hand, so only the left one can point
// at it.
void point(xr::Frame& frame, il2cpp::Object* camera, const Pose& toWorld);

// The quick select bag hangs from the right hand. Its items are taken with the left one, by touching them:
// the game is given a ray that goes through what the hand is on, or one that meets nothing.
// `hand` is the bone of the left hand, null when it is not tracked.
void reach(il2cpp::Object* camera, const Pose* hand);
bool touching(); // and the game has noticed

} // namespace sonsvr::inventory
