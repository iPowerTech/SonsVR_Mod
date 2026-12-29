#include "config.h"

#include "log.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>

namespace sonsvr {

Config g_config;

namespace {

std::wstring g_path;

Config& c = g_config;

#define NUMBER(key, member, min, max) {L##key, &c.member, nullptr, min, max, 0, nullptr, nullptr}
#define TOGGLE(key, member) {L##key, nullptr, &c.member, 0, 1, 0, nullptr, nullptr}
#define SHOWN(key, member, min, max, column, group, label) \
    {L##key, &c.member, nullptr, min, max, column, L##group, L##label}
#define SHOWN_TOGGLE(key, member, column, group, label) {L##key, nullptr, &c.member, 0, 1, column, L##group, L##label}
#define CHEAT(key, member, label) {L##key, nullptr, &c.member, 0, 1, 0, L"Never runs down", L##label, true}

const Setting kSettings[] = {
    TOGGLE("Enabled", enabled),
    NUMBER("NearClip", nearClip, 0.01f, 1.0f),
    TOGGLE("SharedCulling", sharedCulling),
    TOGGLE("MirrorFlipY", mirrorFlipY),
    NUMBER("MenuRaise", menuRaise, 0.0f, 3.0f),
    TOGGLE("BuildRotateWithGrip", buildRotateWithGrip),
    NUMBER("ShoulderAlignAngle", shoulderAlign, 5.0f, 90.0f),
    NUMBER("ShoulderReleaseAngle", shoulderRelease, 5.0f, 120.0f),
    NUMBER("MinHandSeparation", handSeparation, 0.05f, 1.0f),
    NUMBER("MaxBodyTilt", maxBodyTilt, 5.0f, 180.0f),
    NUMBER("ElbowBack", elbowBack, 0.0f, 0.6f),
    NUMBER("ElbowWeight", elbowWeight, 0.0f, 1.0f),
    TOGGLE("InterfacePanel", interfacePanel),
    NUMBER("LaserRange", laserRange, 1.0f, 50.0f),
    NUMBER("SettingsDistance", settingsDistance, 0.5f, 5.0f),
    NUMBER("SettingsHeight", settingsHeight, 0.3f, 5.0f),
    NUMBER("InventoryLift", inventoryLift, 0.0f, 1.0f),
    TOGGLE("InventoryAdaptiveLift", inventoryAdaptiveLift),
    NUMBER("InventoryProbeRadius", inventoryProbeRadius, 0.0f, 3.0f),
    TOGGLE("VolumetricsOff", volumetricsOff),
    NUMBER("JobWorkers", jobWorkers, 0.0f, 128.0f),
    TOGGLE("Profile", profile),

    SHOWN("RenderScale", renderScale, 0.4f, 1.2f, 0, "View", "Render scale"),
    SHOWN("FovWidth", fovWidth, 0.6f, 1.0f, 0, "View", "Field of view, width"),
    SHOWN("FovHeight", fovHeight, 0.6f, 1.0f, 0, "View", "Field of view, height"),
    SHOWN("EyeHeight", eyeHeight, -0.2f, 0.5f, 0, "Viewpoint", "Height"),
    SHOWN("ViewSideways", viewSideways, -0.5f, 0.5f, 0, "Viewpoint", "Sideways"),
    SHOWN("ViewForward", viewForward, -0.5f, 0.5f, 0, "Viewpoint", "Forward"),
    SHOWN("PositionalRange", positionalRange, 0.0f, 0.8f, 0, "Viewpoint", "Head movement range"),
    SHOWN("RunCrouchThreshold", runCrouchThreshold, 0.5f, 0.98f, 0, "Movement", "Run and crouch need"),
    SHOWN("StrafeThreshold", strafeThreshold, 0.2f, 0.9f, 0, "Movement", "Step sideways needs"),
    SHOWN_TOGGLE("SmoothTurn", smoothTurn, 0, "Turning", "Smooth turning"),
    SHOWN("SnapAngle", snapAngle, 15.0f, 90.0f, 0, "Turning", "Snap angle, degrees"),
    SHOWN("SmoothSpeed", smoothSpeed, 30.0f, 240.0f, 0, "Turning", "Smooth, degrees/second"),
    SHOWN_TOGGLE("BodyFollowsHead", bodyFollowsHead, 0, "Turning", "Turn body while standing still"),
    SHOWN_TOGGLE("DesktopMirror", desktopMirror, 0, "Performance", "Desktop shows an eye"),
    SHOWN_TOGGLE("CameraEffectsOff", cameraEffectsOff, 0, "Performance", "Camera effects off"),
    SHOWN_TOGGLE("ScreenSpaceOff", screenSpaceOff, 0, "Performance", "Screen space effects off"),
    {L"HeadsetHeight", &c.headsetHeight, nullptr, 0.0f, 2.4f, 0, L"Comfort", L"Headset height", false, true},
    SHOWN_TOGGLE("PhysicalCrouch", physicalCrouch, 0, "Comfort", "Crouch by crouching yourself"),
    SHOWN_TOGGLE("PlaySeated", seated, 0, "Comfort", "Play seated"),
    SHOWN("DarkEdges", darkEdges, 0.0f, 1.0f, 0, "Comfort", "Dark edges, 0 is off"),

    SHOWN_TOGGLE("Arms", arms, 1, "Arms", "Follow the controllers"),
    SHOWN("ArmStrength", armStrength, 0.0f, 1.0f, 1, "Arms", "Strength"),
    SHOWN_TOGGLE("SolidWeapons", solidWeapons, 1, "Arms", "Held items are solid"),
    SHOWN_TOGGLE("BuildByHand", buildByHand, 1, "Arms", "Build where the hand points"),
    SHOWN_TOGGLE("ManualReload", manualReload, 1, "Arms", "Reload guns by hand"),
    SHOWN("LeftPitch", leftPitch, -45.0f, 45.0f, 1, "Arms", "Left hand pitch"),
    SHOWN("LeftYaw", leftYaw, -45.0f, 45.0f, 1, "Arms", "Left hand yaw"),
    SHOWN("LeftRoll", leftRoll, -45.0f, 45.0f, 1, "Arms", "Left hand roll"),
    SHOWN("RightPitch", rightPitch, -45.0f, 45.0f, 1, "Arms", "Right hand pitch"),
    SHOWN("RightYaw", rightYaw, -45.0f, 45.0f, 1, "Arms", "Right hand yaw"),
    SHOWN("RightRoll", rightRoll, -45.0f, 45.0f, 1, "Arms", "Right hand roll"),
    SHOWN("ElbowOutward", elbowOutward, 0.1f, 0.8f, 1, "Arms", "Elbows outward"),
    SHOWN("ElbowDown", elbowDown, 0.0f, 0.6f, 1, "Arms", "Elbows down"),
    SHOWN_TOGGLE("LeftHanded", leftHanded, 1, "Controllers", "Left-handed, mirrored buttons"),
    SHOWN("Vibration", vibration, 0.0f, 1.0f, 1, "Controllers", "Vibration, 0 is off"),
    SHOWN("HudDistance", hudDistance, 0.5f, 5.0f, 1, "Interface", "Display distance"),
    SHOWN("HudWidth", hudWidth, 0.5f, 5.0f, 1, "Interface", "Display width"),
    SHOWN("HudSideways", hudSideways, -1.0f, 1.0f, 1, "Interface", "Display sideways"),
    SHOWN("HudHeight", hudHeight, -1.0f, 1.0f, 1, "Interface", "Display height"),
    SHOWN("MenuDistance", menuDistance, 0.6f, 5.0f, 1, "Interface", "Menu distance"),
    SHOWN("MenuWidth", menuWidth, 0.5f, 5.0f, 1, "Interface", "Menu width"),
    SHOWN_TOGGLE("InventoryLaser", inventoryLaser, 1, "Interface", "Point at the inventory"),
    SHOWN_TOGGLE("InventoryHideBody", inventoryHideBody, 1, "Interface", "Hide the body in the inventory"),

    CHEAT("InfiniteAmmo", infiniteAmmo, "Infinite ammo"),
    CHEAT("InfiniteHealth", infiniteHealth, "Infinite health"),
    CHEAT("InfiniteStamina", infiniteStamina, "Infinite stamina"),
    CHEAT("InfiniteHunger", infiniteHunger, "Infinite hunger"),
    CHEAT("InfiniteThirst", infiniteThirst, "Infinite thirst"),
    CHEAT("InfiniteSleep", infiniteSleep, "Infinite sleep"),
};

} // namespace

void Setting::write(float value) const {
    if (toggle != nullptr) {
        *toggle = value >= 0.5f;
    } else if (std::isfinite(value)) {
        *number = std::clamp(value, min, max);
    }
}

const Setting* settings(size_t& count) {
    count = std::size(kSettings);
    return kSettings;
}

void loadConfig(const wchar_t* directory) {
    g_path = std::wstring(directory) + L"\\SonsVR.ini";
    std::string changed;
    for (const Setting& setting : kSettings) {
        const float standard = setting.read();
        wchar_t text[64];
        GetPrivateProfileStringW(L"SonsVR", setting.key, L"", text, 64, g_path.c_str());
        wchar_t* end = nullptr;
        const float value = wcstof(text, &end);
        if (end != text) {
            setting.write(setting.toggle != nullptr ? (value != 0 ? 1.0f : 0.0f) : value);
        }
        if (std::abs(setting.read() - standard) > 1e-4f) {
            char entry[96];
            snprintf(entry, sizeof(entry), " %ls=%.3g", setting.key, setting.read());
            changed += entry;
        }
    }
    LOG_INFO("Settings that differ from the defaults:%s", changed.empty() ? " none" : changed.c_str());
}

void saveConfig() {
    int saved = 0;
    for (const Setting& setting : kSettings) {
        if (setting.label == nullptr) {
            continue;
        }
        wchar_t text[32];
        swprintf_s(text, setting.toggle != nullptr ? L"%.0f" : L"%.3f", setting.read());
        saved += WritePrivateProfileStringW(L"SonsVR", setting.key, text, g_path.c_str()) != 0;
    }
    LOG_INFO("%d settings saved", saved);
}

} // namespace sonsvr
