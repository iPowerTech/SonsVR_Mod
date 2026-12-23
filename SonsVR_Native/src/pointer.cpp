#include "pointer.h"

#include "config.h"
#include "input.h"
#include "log.h"

#include <algorithm>
#include <cmath>

namespace sonsvr::pointer {

namespace {

constexpr float kPress = 0.6f, kRelease = 0.4f; // trigger travel, apart so that it cannot flicker
constexpr float kIdleBeam = 1.0f;               // metres, when it points at nothing
constexpr float kScrollSpeed = 12.0f;           // per frame at full deflection; one wheel notch is 120
constexpr float kStickDeadZone = 0.2f;
constexpr float kSteerSpeed = 0.5f; // widths of the panel per second

int g_hand = 1;
bool g_down[2] = {};
bool g_active = false; // a menu is up
bool g_pressed = false;  // as last told to the game
bool g_swallow = false;  // the current press does not click
bool g_steering = false; // the pointer is being moved with a stick
Vec2 g_last;             // pixels from the top left corner

// Pixels from the top left corner of the interface.
void sendMouse(float x, float y, int height, bool pressed, float scroll) {
    g_last = {x, y};
    input::mouse({x, static_cast<float>(height) - y}, pressed ? 1 : 0, scroll);
    if (pressed != g_pressed) {
        g_pressed = pressed;
        LOG_INFO("Pointer %s at %.0f, %.0f", pressed ? "pressed" : "released", x, y);
    }
}

} // namespace

void useHand(int hand) {
    g_hand = hand;
}

int activeHand() {
    return g_hand;
}

bool chooseHand(const xr::Frame& frame) {
    for (int i = 0; i < 2; ++i) {
        const xr::Hand& hand = frame.hands[i];
        const bool was = g_down[i];
        g_down[i] = hand.valid && hand.trigger > (was ? kRelease : kPress);
        if (g_down[i] && !was && i != g_hand && !g_pressed) {
            g_hand = i; // this press only takes the beam over
            g_swallow = true;
        }
    }
    if (!frame.hands[g_hand].valid && frame.hands[1 - g_hand].valid) {
        g_hand = 1 - g_hand;
    }
    if (!g_down[g_hand]) {
        g_swallow = false;
    }
    return g_down[g_hand] && !g_swallow;
}

void ignoreHeldTriggers() {
    g_down[0] = g_down[1] = true;
    g_swallow = true;
}

bool aim(const xr::Frame& frame, xr::Pointers& out, const Pose& panel, float width, float height, Vec2& at) {
    bool pointing = false;
    for (int i = 0; i < 2; ++i) {
        const xr::Hand& hand = frame.hands[i];
        if (!hand.valid) {
            continue;
        }
        xr::Beam& beam = out.beams[i];
        beam.visible = true;
        beam.from = hand.aim.position;
        beam.to = beam.from + rotate(hand.aim.rotation, {0, 0, kIdleBeam});
        Vec2 hit;
        Vec3 point;
        if (!hitPanel(hand.aim, panel, width, height, hit, point) ||
            length(point - beam.from) > g_config.laserRange) {
            continue;
        }
        beam.to = point;
        if (i == g_hand) {
            pointing = true;
            at = hit;
            out.dotVisible = true;
            out.dot = {point, panel.rotation};
        }
    }
    return pointing;
}

void update(xr::Frame& frame, bool menu, float dt) {
    xr::Panel& panel = frame.panel;
    const auto release = [&panel] {
        if (g_pressed) {
            sendMouse(g_last.x, g_last.y, panel.height, false, 0);
        }
    };
    const bool active = menu && panel.texture != nullptr;
    if (active != g_active) {
        g_active = active;
        g_steering = false;
        release();
        if (active) {
            ignoreHeldTriggers(); // one held while a menu opens must not click in it
        }
    }
    if (!active) {
        return;
    }
    const bool click = chooseHand(frame);
    const float width = static_cast<float>(panel.width), height = static_cast<float>(panel.height);
    Vec2 at;
    if (aim(frame, frame.pointers, panel.pose, panel.widthMetres, panel.widthMetres * height / width, at)) {
        g_steering = false;
        panel.cursorX = -1; // the dot replaces the arrow
        const float stick = frame.hands[g_hand].stick.y;
        sendMouse(at.x * width, at.y * height, panel.height, click,
                  std::abs(stick) > kStickDeadZone ? stick * kScrollSpeed : 0.0f);
        return;
    }

    // With the beam off the panel a stick moves the pointer, so that tired arms can stay down.
    Vec2 stick = frame.hands[1].stick;
    if (std::hypot(stick.x, stick.y) < kStickDeadZone) {
        stick = frame.hands[0].stick;
    }
    const bool moving = std::hypot(stick.x, stick.y) >= kStickDeadZone;
    if (moving && !g_steering) {
        g_steering = true;
        g_last = {std::clamp(g_last.x, 0.0f, width - 1), std::clamp(g_last.y, 0.0f, height - 1)};
    }
    if (!g_steering) {
        release();
        return;
    }
    if (moving) {
        g_last.x = std::clamp(g_last.x + stick.x * kSteerSpeed * width * dt, 0.0f, width - 1);
        g_last.y = std::clamp(g_last.y - stick.y * kSteerSpeed * width * dt, 0.0f, height - 1);
    }
    sendMouse(g_last.x, g_last.y, panel.height, click, 0);
    panel.cursorX = static_cast<int>(g_last.x);
    panel.cursorY = static_cast<int>(g_last.y);
}

} // namespace sonsvr::pointer
