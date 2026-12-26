#pragma once

// The OpenXR side: instance, session, frame loop and submission.
//
// Threading follows what Direct3D 11 demands of an OpenXR application. Everything that may touch the
// immediate context (session creation, xrBeginFrame, swapchain access, xrEndFrame) runs on the render
// thread of Unity, reached through plugin events. Waiting, locating and event polling stay on the
// main thread.

#include "xr_math.h"

#include <cstdint>

struct ID3D11Resource;

namespace sonsvr::xr {

enum RenderEvent : int {
    kCreateSession = 1,
    kBeginFrame = 2,
    kEndFrame = 3,
    kSaveTexture = 4,
    kResizeEyes = 5,
};

// One controller, in tracking space and Unity axes.
struct Hand {
    bool valid = false;
    Pose aim;      // where it points
    Pose grip;     // where it is held
    Vec3 velocity; // metres per second
    Vec3 turning;  // radians per second about each axis, as cross() wants it
    float trigger = 0, squeeze = 0;
    Vec2 stick;
    bool stickClick = false;
    bool primary = false, secondary = false; // X and Y on the left, A and B on the right
    bool menu = false;
};

struct Beam {
    bool visible = false;
    Vec3 from, to; // tracking space
};

// What the controllers point with, drawn over everything else.
struct Pointers {
    Beam beams[2];
    bool dotVisible = false; // where the beam in use lands
    Pose dot;
};

// A picture made by the mod itself, one 32 bit pixel after the other, top row first, colours multiplied
// by their alpha. The pixels must stay untouched for a few frames after a change of version.
struct Picture {
    const uint32_t* pixels = nullptr; // null when hidden
    int width = 0, height = 0;
    unsigned version = 0;
    Pose pose; // tracking space
    float widthMetres = 0;
};

// The flat interface of the game, shown as a panel. The runtime composites it on top of the scene, so
// it stays sharp and goes through none of the image effects.
struct Panel {
    ID3D11Resource* texture = nullptr; // null when there is nothing to show; top row first
    int width = 0, height = 0;
    bool headLocked = false; // the pose is relative to the head instead of the tracking space
    Pose pose;               // Unity axes
    float widthMetres = 0;
    int cursorX = -1, cursorY = -1; // pixels from the top left corner, negative when hidden
};

// Written to a file by kSaveTexture. Developer aid.
struct SavedTexture {
    ID3D11Resource* texture = nullptr;
    char path[64] = {};
    EyeView eye;        // for the dark edges, which are drawn into it first
    float darkness = 0;
};

// One frame in flight, handed from the main thread to the render thread.
struct Frame {
    int64_t displayTime = 0;
    bool shouldRender = false; // the runtime wants an image and tracking is valid
    bool recentred = false;    // the tracking space has moved since the last tracked frame
    bool rendered = false;     // both eyes have actually been drawn
    Pose head;                 // tracking space, Unity axes
    bool floorKnown = false;
    float floor = 0;           // height of the real floor in the tracking space
    float darkness = 0;        // of the edges of the view, 0 to 1
    Hand hands[2]; // left, right
    Panel panel;
    Picture settings;
    Pointers pointers;
    EyeView eyes[2];           // relative to the head
    float rawEyes[2][11] = {}; // pose and field of view as reported, returned to the runtime untouched
};

struct Timings {
    double gpuMs = 0;    // between the first and last command of the frame
    double submitMs = 0; // render thread, copying the eyes and ending the frame
};

// Main thread. Connects to the runtime; false means the mod has nothing to do in this session.
bool start();
void eyeSize(float scaleX, float scaleY, int& width, int& height);
void setEyeTextures(ID3D11Resource* left, ID3D11Resource* right, int width, int height);
void pollEvents();

// Changes the resolution of a running session: new textures, then kResizeEyes on the render thread.
void prepareResize(ID3D11Resource* left, ID3D11Resource* right, int width, int height);
bool sessionRequested(); // true once, when the render thread should create the session
bool sessionRunning();

// Blocks until the runtime wants the next frame. The field of view is cut to these fractions.
Frame* waitFrame(float fovWidth, float fovHeight);

// Head and controllers where they are expected to be when the coming frame is shown, for what has to be
// decided before waitFrame. False when they are not known.
bool predict(Frame& out);
Timings takeTimings();

// Main thread. Lets a controller vibrate, 0 is the left one. Ends what it was doing.
void vibrate(int hand, float strength, float ms);

// Render thread. Signature dictated by CommandBuffer.IssuePluginEventAndData.
void __stdcall onRenderEvent(int event, void* data);

} // namespace sonsvr::xr
