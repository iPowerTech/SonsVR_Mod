#include "throwing.h"

#include "aim.h"
#include "clock.h"
#include "hands.h"
#include "haptics.h"
#include "log.h"
#include "two_hands.h"

#include <algorithm>
#include <string>

namespace sonsvr::throwing {

namespace {

using il2cpp::Object;
using il2cpp::Ref;
using unity::api;
using unity::isAlive;

constexpr float kThrow = 2.0f;     // metres per second, away from the player
constexpr float kBegins = 1.0f;    // from here on the line stays where it is
constexpr double kLateMs = 120;    // the fingers often open when the arm is already slowing down
constexpr double kFinishMs = 150;  // until the game takes it out of the inventory
constexpr double kReadyMs = 1000;  // for the character to take the next one out
constexpr Vec3 kBesideHead{0.3f, -0.4f, 0.3f}; // from the eyes the line would only be seen as a point
constexpr float kInwards = -1.7f; // degrees, to meet the look ten metres away

bool g_aiming = false;
bool g_swinging = false; // the arm moves forward
bool g_gripped = false;
float g_fastest = 0;     // of this swing
double g_fastAt = 0;     // when the arm was last fast enough for a throw

Pose g_from;

Ref g_item;         // about to be thrown
double g_since = 0; // when it came to the hand

Ref g_thrown; // left the hand, the game has yet to be told that the movement is over
double g_thrownAt = -1e9;

const unity::Throwable* kindOf(Object* controller) {
    const std::string name = il2cpp::className(controller);
    for (const unity::Throwable& kind : api.throwables) {
        if (name == kind.name) {
            return &kind;
        }
    }
    return nullptr;
}

// What can be thrown now, with the object of the game that does it.
Object* held(bool aimed) {
    Object* controller = aim::thrownItem();
    if (controller == nullptr && aimed && hands::spear() && !two_hands::holding()) {
        controller = hands::meleeController();
    }
    return controller != nullptr && isAlive(controller) && kindOf(controller) != nullptr ? controller : nullptr;
}

void throwIt(Object* controller, float speed) {
    const unity::Throwable& kind = *kindOf(controller);
    if (!kind.isIdle(controller) && nowMs() - std::max(g_since, g_thrownAt) < kReadyMs) {
        return; // still being taken out. While aiming it need not be idle
    }
    kind.leaveHand(controller);
    g_thrown.set(controller);
    g_thrownAt = nowMs();
    LOG_INFO("Thrown by hand: %s, hand at %.1f m/s", kind.name, speed);
}

void followArm(const xr::Hand& hand, Quat head) {
    const Vec3 ahead = rotate(yawOnly(head), {0, 0, 1});
    const float speed = hand.valid ? dot(hand.velocity, ahead) : 0;
    if (speed >= kThrow) {
        g_fastAt = nowMs();
    }
    g_swinging = speed >= kBegins || nowMs() - g_fastAt < kLateMs;
    g_fastest = g_swinging ? std::max(g_fastest, speed) : 0;
}

} // namespace

bool update(const xr::Hand& hand, Quat head, bool free, bool aimed, bool gripped, bool pulled, bool& attack) {
    const bool opened = g_gripped && !gripped;
    g_gripped = gripped;
    followArm(hand, head);
    if (g_thrown.get() != nullptr) {
        attack = false;
        if (nowMs() - g_thrownAt > kFinishMs) {
            if (isAlive(g_thrown.get())) {
                kindOf(g_thrown.get())->finish(g_thrown.get());
            }
            g_thrown.set(nullptr);
        }
        return true;
    }
    Object* item = free ? held(aimed || opened) : nullptr; // still in the hand when the grip has just opened
    g_aiming = item != nullptr && aimed;
    if (g_item.get() != item) {
        g_item.set(item);
        g_since = nowMs();
    }
    attack = pulled;
    if (item != nullptr && opened && nowMs() - g_fastAt < kLateMs) {
        throwIt(item, g_fastest);
    }
    return item != nullptr;
}

bool aiming() {
    return g_aiming;
}

bool threw(double since) {
    return g_thrownAt >= since;
}

void look(const Pose& head) {
    if (!g_swinging) {
        g_from = head * Pose{kBesideHead, fromYaw(kInwards)};
    }
}

Pose from() {
    return g_from;
}

} // namespace sonsvr::throwing
