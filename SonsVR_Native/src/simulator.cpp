#include "simulator.h"

#include "clock.h"
#include "log.h"

#include <windows.h>

#include <cmath>
#include <fstream>
#include <sstream>

namespace sonsvr::simulator {

namespace {

wchar_t g_path[MAX_PATH] = {};
xr::Frame g_state;
std::string g_save, g_saved;
FILETIME g_written = {};
double g_nextLook = 0;
bool g_flat = false;
std::string g_recentred;

Pose readPose(std::istream& in) {
    Vec3 at;
    float pitch = 0, yaw = 0, roll = 0;
    in >> at.x >> at.y >> at.z >> pitch >> yaw >> roll;
    return {at, fromEuler(pitch, yaw, roll)};
}

void press(const std::string& name) {
    xr::Hand &left = g_state.hands[0], &right = g_state.hands[1];
    if (name == "ltrigger") left.trigger = 1;
    else if (name == "rtrigger") right.trigger = 1;
    else if (name == "lgrip") left.squeeze = 1;
    else if (name == "rgrip") right.squeeze = 1;
    else if (name == "x") left.primary = true;
    else if (name == "y") left.secondary = true;
    else if (name == "a") right.primary = true;
    else if (name == "b") right.secondary = true;
    else if (name == "menu") left.menu = true;
    else if (name == "lclick") left.stickClick = true;
    else if (name == "rclick") right.stickClick = true;
    else LOG_WARN("Simulator: unknown button '%s'", name.c_str());
}

void load() {
    const double now = nowMs();
    if (now < g_nextLook) {
        return;
    }
    g_nextLook = now + 20;
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(g_path, GetFileExInfoStandard, &data) ||
        CompareFileTime(&data.ftLastWriteTime, &g_written) == 0) {
        return;
    }
    std::ifstream file(g_path);
    if (!file) {
        return; // being written right now
    }
    g_written = data.ftLastWriteTime;
    g_state = {};
    g_flat = false;
    g_state.head.position = {0, 1.7f, 0};
    g_state.floorKnown = true;
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream in(line);
        std::string word;
        in >> word;
        if (word == "head") {
            g_state.head = readPose(in);
        } else if (word == "left" || word == "right") {
            xr::Hand& hand = g_state.hands[word == "right"];
            hand.valid = true;
            hand.aim = hand.grip = readPose(in);
        } else if (word == "lstick" || word == "rstick") {
            Vec2& stick = g_state.hands[word == "rstick"].stick;
            in >> stick.x >> stick.y;
        } else if (word == "lspeed" || word == "rspeed") {
            Vec3& speed = g_state.hands[word == "rspeed"].velocity;
            in >> speed.x >> speed.y >> speed.z;
        } else if (word == "lturn" || word == "rturn") {
            Vec3& turning = g_state.hands[word == "rturn"].turning;
            in >> turning.x >> turning.y >> turning.z;
        } else if (word == "press") {
            while (in >> word) {
                press(word);
            }
        } else if (word == "flat") {
            g_flat = true;
        } else if (word == "recentre") {
            in >> word;
            g_state.recentred = word != g_recentred;
            g_recentred = word;
        } else if (word == "floor") {
            in >> g_state.floor;
        } else if (word == "save") {
            in >> g_save;
        }
    }
    for (int eye = 0; eye < 2; ++eye) {
        g_state.eyes[eye] = {{{eye == 0 ? -0.032f : 0.032f, 0, 0}, {}}, {-1.0f, 1.0f, -1.0f, 1.0f}};
    }
    g_state.shouldRender = true;
}

bool scripted() {
    static const bool on = [] {
        const DWORD length = GetEnvironmentVariableW(L"SONSVR_SIMULATOR", g_path, MAX_PATH);
        if (length == 0 || length >= MAX_PATH) {
            return false;
        }
        LOG_WARN("Simulated headset, driven by %ls", g_path);
        return true;
    }();
    return on;
}

} // namespace

bool overHeadset() {
    static const bool on = scripted() && GetEnvironmentVariableW(L"SONSVR_SIMULATOR_HEADSET", nullptr, 0) != 0;
    return on;
}

bool active() {
    return scripted() && !overHeadset();
}

void overlay(xr::Frame& frame) {
    load();
    frame.head = g_state.head;
    frame.floorKnown = g_state.floorKnown;
    frame.floor = g_state.floor;
    frame.hands[0] = g_state.hands[0];
    frame.hands[1] = g_state.hands[1];
    frame.recentred = g_state.recentred;
    g_state.recentred = false;
}

bool flat() {
    load();
    return g_flat;
}

void fill(xr::Frame& frame) {
    load();
    frame = g_state;
    g_state.recentred = false;
}

bool predict(xr::Frame& frame) {
    load();
    frame = g_state;
    return !g_state.recentred;
}

void eyeSize(int& width, int& height) {
    width = height = 1200;
}

bool saveWanted(std::string& name) {
    if (g_save == g_saved) {
        return false;
    }
    name = g_saved = g_save;
    return !name.empty();
}

} // namespace sonsvr::simulator
