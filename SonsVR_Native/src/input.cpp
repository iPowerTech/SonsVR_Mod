#include "input.h"

#include "clock.h"
#include "log.h"
#include "unity.h"

#include <cstring>

namespace sonsvr::input {

namespace {

using unity::api;

constexpr int kKeyBytes = 14; // 111 keys, one bit each
constexpr double kTapMs = 100;

// What the engine reads from its input queue: an event header followed by the state of the device.
#pragma pack(push, 1)
struct Header {
    uint32_t type = 'STAT';
    uint16_t size = 0;
    uint16_t deviceId = 0;
    double time = 0;
    int32_t eventId = 0;
    uint32_t format = 0;
};
struct MouseEvent {
    Header header;
    Vec2 position, delta, scroll;
    uint16_t buttons = 0;
    uint16_t displayIndex = 0;
    uint16_t clickCount = 0;
};
struct KeyboardEvent {
    Header header;
    uint8_t keys[kKeyBytes] = {};
};
struct GamepadState {
    uint32_t buttons = 0;
    Vec2 left, right;
    float leftTrigger = 0, rightTrigger = 0;
};
struct GamepadEvent {
    Header header;
    GamepadState state;
};
#pragma pack(pop)
static_assert(sizeof(MouseEvent) == 54 && sizeof(KeyboardEvent) == 38 && sizeof(GamepadEvent) == 52);

bool g_held[kKeyBytes * 8] = {};
double g_tapUntil[kKeyBytes * 8] = {};
uint8_t g_sent[kKeyBytes] = {};
Vec2 g_position;

constexpr int kButtons = 14;
il2cpp::Ref g_gamepad;
GamepadState g_pad;
double g_buttonUntil[kButtons] = {};
bool g_padBusy = false;

bool fill(Header& header, il2cpp::Object* device, uint32_t format, size_t size) {
    if (device == nullptr) {
        return false;
    }
    header.format = format;
    header.size = static_cast<uint16_t>(size);
    header.deviceId = static_cast<uint16_t>(api.InputDevice_get_deviceId(device));
    header.time = api.Input_get_currentTime();
    return true;
}

il2cpp::Object* gamepad() {
    if (g_gamepad.get() == nullptr) {
        g_gamepad.set(api.InputSystem_AddDevice(unity::text("Gamepad"), unity::text("SonsVR"), nullptr));
        LOG_INFO("Gamepad for the motion controllers %s", g_gamepad.get() != nullptr ? "added" : "missing");
    }
    return g_gamepad.get();
}

// Like the keyboard: silent while nothing is pressed, so that a real gamepad keeps working.
void flushGamepad() {
    const double now = nowMs();
    for (int i = 0; i < kButtons; ++i) {
        if (g_buttonUntil[i] > now) {
            g_pad.buttons |= 1u << i;
        }
    }
    const GamepadState rest;
    const bool busy = memcmp(&g_pad, &rest, sizeof(rest)) != 0;
    if (busy || g_padBusy) {
        alignas(8) GamepadEvent event;
        if (fill(event.header, gamepad(), 'GPAD', sizeof(event))) {
            event.state = g_pad;
            api.Input_QueueInputEvent(&event);
            g_padBusy = busy;
        }
    }
    g_pad = {};
}

void flushKeyboard();

} // namespace

void hold(Button button, bool down) {
    g_pad.buttons |= down ? 1u << button : 0u;
}

void tap(Button button, double milliseconds) {
    g_buttonUntil[button] = nowMs() + milliseconds;
}

void stick(Vec2 left) {
    g_pad.left = left;
}

void triggers(float left, float right) {
    g_pad.leftTrigger = left;
    g_pad.rightTrigger = right;
}

void flush() {
    flushGamepad();
    flushKeyboard();
}

void hold(Key key, bool down) {
    g_held[key] = down;
}

void tap(Key key) {
    g_tapUntil[key] = nowMs() + kTapMs;
}

// While nothing of ours is down no event is sent at all, so that a real keyboard keeps working. While
// something is, it is repeated every frame: an event of the real keyboard would otherwise undo it.
namespace {
void flushKeyboard() {
    alignas(8) KeyboardEvent event;
    const double now = nowMs();
    bool any = false;
    for (int key = 0; key < kKeyBytes * 8; ++key) {
        if (g_held[key] || g_tapUntil[key] > now) {
            event.keys[key / 8] |= static_cast<uint8_t>(1 << (key % 8));
            any = true;
        }
        g_held[key] = false;
    }
    if (!any && memcmp(event.keys, g_sent, kKeyBytes) == 0) {
        return;
    }
    if (fill(event.header, api.Keyboard_get_current(), 'KEYS', sizeof(event))) {
        memcpy(g_sent, event.keys, kKeyBytes);
        api.Input_QueueInputEvent(&event);
    }
}
} // namespace

void keepWithoutFocus(bool keep) {
    constexpr int kIgnoreFocus = 2; // InputSettings.BackgroundBehavior
    static int standard = -1;
    il2cpp::Object* settings = api.InputSystem_get_settings();
    if (!unity::isAlive(settings)) {
        return;
    }
    if (keep) {
        const int now = api.InputSettings_get_backgroundBehavior(settings);
        if (now != kIgnoreFocus) {
            standard = now;
            api.InputSettings_set_backgroundBehavior(settings, kIgnoreFocus);
        }
    } else if (standard >= 0) {
        api.InputSettings_set_backgroundBehavior(settings, standard);
    }
}

void releaseAll() {
    memset(g_held, 0, sizeof(g_held));
    memset(g_tapUntil, 0, sizeof(g_tapUntil));
    memset(g_buttonUntil, 0, sizeof(g_buttonUntil));
    g_pad = {};
    flush();
}

void mouse(Vec2 position, uint16_t buttons, float scroll) {
    alignas(8) MouseEvent event;
    if (!fill(event.header, api.Mouse_get_current(), 'MOUS', sizeof(event))) {
        return;
    }
    event.position = position;
    event.delta = {position.x - g_position.x, position.y - g_position.y};
    event.scroll = {0, scroll};
    event.buttons = buttons;
    g_position = position;
    api.Input_QueueInputEvent(&event);
}

} // namespace sonsvr::input
