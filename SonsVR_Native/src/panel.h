#pragma once

// The flat interface of the game (menus, dialogs, HUD) as a panel in the headset.
//
// Overlay canvases and UI Toolkit screens never go through a camera, so they are in neither eye. The
// engine can be asked to draw all of them wherever the render target points, which is done here into a
// texture that the OpenXR runtime then shows on a flat surface. Nothing in the scene is touched: the
// game still lays its interface out for the window and still reads the mouse in window coordinates.

#include "unity.h"
#include "xr_runtime.h"

#include <windows.h>

namespace sonsvr::panel {

// Keeps the pipeline from drawing the interface into the eyes while it renders.
class PipelineOverlayOff {
public:
    PipelineOverlayOff();
    ~PipelineOverlayOff();
    PipelineOverlayOff(const PipelineOverlayOff&) = delete;
    PipelineOverlayOff& operator=(const PipelineOverlayOff&) = delete;

    bool wasOn() const { return wasOn_; }

private:
    il2cpp::Object* features_;
    bool wasOn_;
};

// Draws the interface into the panel texture. Call after the pipeline has rendered.
void capture(void* context, il2cpp::Object* camera, HWND window, xr::Panel& out);

// Draws the interface on the game window, for when the pipeline was supposed to and has been stopped.
void drawOnWindow(void* context, il2cpp::Object* camera);

// Decides where the panel stands: fixed in the room for a menu, in front of the eyes during play.
void place(const Pose& head, bool menu, xr::Panel& out);
void recentre();
bool menuOpen(); // also true for the backpack, which is no menu

} // namespace sonsvr::panel
