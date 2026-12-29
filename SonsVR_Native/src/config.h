#pragma once

#include <cstddef>

namespace sonsvr {

constexpr float kEyesAboveAnchor = 0.19f; // metres from what the game hangs its camera from to the eyes of the character

// Runtime settings, read from SonsVR.ini next to the game executable. A missing file or key means the
// default below.
struct Config {
    bool enabled = true;

    // Picture
    float renderScale = 0.70f;       // multiplier on the size the runtime recommends
    float fovWidth = 0.90f;          // fraction of the field of view that is rendered
    float fovHeight = 0.86f;
    float nearClip = 0.05f;          // metres
    bool sharedCulling = true;       // cull once for both eyes instead of once per eye
    bool desktopMirror = true;       // copy the left eye to the game window
    bool mirrorFlipY = true;         // eye targets are stored top down, Unity blits bottom up
    bool cameraEffectsOff = true;    // motion blur, depth of field, distortion, chromatic aberration
    bool screenSpaceOff = true;      // reflections, ambient occlusion, contact shadows
    bool volumetricsOff = false;     // fog and clouds

    // Viewpoint
    float positionalRange = 0.30f;   // metres the head may move from the game's viewpoint
    float eyeHeight = kEyesAboveAnchor;         // metres above the point the game hangs its camera from
    float viewSideways = 0.0f;
    float viewForward = 0.0f;
    float headsetHeight = 0;         // metres above the floor when calibrated, 0 = whenever the view is centred
    bool seated = false;             // only the stick crouches
    bool physicalCrouch = true;      // the character crouches when the player does
    float darkEdges = 0.5f;          // while moved by a stick, 0 = never
    float menuRaise = 0.65f;         // metres the viewpoint is raised behind a menu of the title screen

    // Controllers
    bool leftHanded = false;         // everything one hand does is done by the other
    float vibration = 1.0f;          // of the controllers, 0 = none

    // Movement
    float runCrouchThreshold = 0.85f;
    float strafeThreshold = 0.50f;
    bool buildRotateWithGrip = true;
    bool smoothTurn = false;
    float snapAngle = 30.0f;         // degrees
    float smoothSpeed = 90.0f;       // degrees per second
    bool bodyFollowsHead = false;    // even while standing still
    float shoulderAlign = 35.0f;     // degrees between head and shoulders
    float shoulderRelease = 55.0f;
    float handSeparation = 0.20f;    // metres
    float maxBodyTilt = 45.0f;       // degrees

    // Arms
    bool arms = true;
    float armStrength = 1.0f;
    bool solidWeapons = true;
    bool buildByHand = true;         // pieces go where the hand points, not where the player looks
    bool manualReload = true;        // magazines, slides and pumps are worked with the left hand
    float leftPitch = 0, leftYaw = 0, leftRoll = 0;
    float rightPitch = 0, rightYaw = 0, rightRoll = 0;
    float elbowOutward = 0.45f, elbowBack = 0.15f, elbowDown = 0.25f; // metres
    float elbowWeight = 1.0f;

    // Interface
    bool interfacePanel = true;      // show menus and HUD in the headset
    float menuDistance = 2.0f;       // metres
    float menuWidth = 2.4f;
    float hudDistance = 2.0f;
    float hudWidth = 2.0f;
    float hudSideways = 0.0f;
    float hudHeight = 0.0f;
    float laserRange = 6.0f;
    float settingsDistance = 1.6f;
    float settingsHeight = 1.4f;

    // Inventory
    bool inventoryLaser = true;
    bool inventoryHideBody = true;
    float inventoryLift = 0.15f;     // metres above the ground
    bool inventoryAdaptiveLift = true;
    float inventoryProbeRadius = 0.6f;

    // Cheats: these do not run down
    bool infiniteAmmo = false;
    bool infiniteHealth = false;
    bool infiniteStamina = false;
    bool infiniteHunger = false;
    bool infiniteThirst = false;
    bool infiniteSleep = false;

    float jobWorkers = 6;            // threads the engine may spread its work over, 0 = all it has
    bool profile = true;             // report frame timings every 300 frames
};

extern Config g_config;

constexpr float kStandingAnchor = 1.69f; // metres the game hangs the camera above the feet of a standing character

// One line of the settings, for the file and, when it has a label, for the panel in the headset.
struct Setting {
    const wchar_t* key;
    float* number; // exactly one of the two is set
    bool* toggle;
    float min, max;
    int column; // of the panel
    const wchar_t* group;
    const wchar_t* label; // null when it is only in the file
    bool cheat = false;   // on the page of the cheats
    bool measured = false; // found by the mod, not set by hand

    float read() const { return number != nullptr ? *number : (*toggle ? 1.0f : 0.0f); }
    void write(float value) const;
};

const Setting* settings(size_t& count);
void loadConfig(const wchar_t* directory);
void saveConfig(); // only the values shown in the panel; comments in the file are kept

} // namespace sonsvr
