#pragma once

// Developer aid: a headset and controllers made of text. With the environment variable SONSVR_SIMULATOR
// set to the path of a script, no headset is used; the pose, sticks and buttons are read from that file
// whenever it changes, and "save <name>" writes what the left eye and the panels show to bitmaps.
//
//     head x y z  pitch yaw roll          metres and degrees, x right, y up, z forward
//     left x y z  pitch yaw roll          likewise "right"; a hand not mentioned is not tracked
//     lstick x y    rstick x y            likewise lspeed and rspeed x y z, metres per second, lturn and rturn, radians per second
//     press ltrigger rgrip a b x y menu lclick rclick
//     flat                                the mod steps aside, for comparison
//     recentre name                       tells the mod that the tracking space moved, once per name
//     save name
//
// With SONSVR_SIMULATOR_HEADSET set as well, a real headset shows the picture and sets the pace, and only the
// pose and the controllers come from the script. For measuring; "flat" and "save" do nothing then.

#include "xr_runtime.h"

#include <string>

namespace sonsvr::simulator {

bool active();      // no headset at all
bool overHeadset(); // only pose and controllers are simulated
void overlay(xr::Frame& frame);
bool flat();
void fill(xr::Frame& frame);
bool predict(xr::Frame& frame); // like xr::predict
void eyeSize(int& width, int& height);
bool saveWanted(std::string& name); // once for every new name

} // namespace sonsvr::simulator
