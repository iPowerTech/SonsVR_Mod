#include "reach.h"

#include "clock.h"
#include "gameplay.h"
#include "haptics.h"
#include "hook.h"
#include "log.h"
#include "reload.h"
#include "two_hands.h"

#include <algorithm>
#include <string>
#include <utility>

namespace sonsvr::reach {

namespace {

using il2cpp::MethodInfo;
using il2cpp::Object;
using il2cpp::Ref;
using unity::api;
using unity::isAlive;

// Of the left hand, from its bone. On the right one everything points the other way.
constexpr Vec3 kPalm{0.030f, 0.100f, 0.0f}, kFingers{0.030f, 0.155f, 0.0f};
constexpr float kAround = 0.12f; // metres around the palm where things are looked for
constexpr float kTouch = 0.05f;  // from the skin; things in the grass are hard to see
constexpr float kMiddle = 0.18f; // the balls around small things are much larger than those: from their middle
constexpr float kLargest = 1.2f; // half the size: larger ones are areas, not things
constexpr float kFirst = 100.0f; // more than the game gives for looking at something
constexpr float kKeep = 0.03f;   // metres another one has to be closer by
constexpr double kFreshMs = 200;

struct Touched {
    Ref collider;
    float distance = 0;
};
Touched g_touched[2];
Vec3 g_palm[2], g_tips[2], g_speed[2];
double g_placed[2] = {-1e9, -1e9};
bool g_felt[2] = {};

void look(int side, int layer) {
    Touched& now = g_touched[side];
    Object* before = now.collider.get();
    Object* nearest = nullptr;
    float best = 0;
    if (nowMs() - g_placed[side] < kFreshMs) {
        auto* list = api.Physics_OverlapSphere(g_palm[side], kAround, 1 << layer, unity::kDefaultTriggers);
        for (int i = 0; list != nullptr && i < il2cpp::arrayLength(list); ++i) {
            Object* collider = il2cpp::arrayItem(list, i);
            if (!isAlive(collider)) {
                continue;
            }
            const unity::Bounds bounds = api.Collider_get_bounds(collider);
            if (std::max({bounds.extents.x, bounds.extents.y, bounds.extents.z}) > kLargest) {
                continue;
            }
            const bool ball = il2cpp::className(collider) != "BoxCollider";
            float gap = kTouch;
            for (const Vec3 skin : {g_palm[side], g_tips[side]}) {
                if (!ball) {
                    gap = std::min(gap, length(api.Collider_ClosestPoint(collider, skin) - skin));
                } else if (length(bounds.center - skin) < kMiddle) {
                    gap = 0;
                }
            }
            if (gap >= kTouch) {
                continue;
            }
            const float distance = gap + length(bounds.center - g_palm[side]) - (collider == before ? kKeep : 0.0f);
            if (nearest == nullptr || distance < best) {
                nearest = collider;
                best = distance;
            }
        }
    }
    if (nearest != before) {
        now.collider.set(nearest);
    }
    now.distance = best;
}

// The game gives a score to everything in front of the player and offers the highest.
float (*g_originalScore)(Object*, Object*, const MethodInfo*) = nullptr;
float hookedScore(Object* self, Object* collider, const MethodInfo* method) {
    const float score = g_originalScore(self, collider, method);
    for (const Touched& touched : g_touched) {
        if (collider != nullptr && touched.collider.get() == collider) {
            return kFirst - touched.distance + (g_felt[&touched - g_touched] ? kKeep : 0.0f);
        }
    }
    return score;
}

void (*g_originalUpdate)(Object*, const MethodInfo*) = nullptr;
void hookedUpdate(Object* self, const MethodInfo* method) {
    const int layer = unity::field<int>(self, api.grabber_layer);
    for (int side = 0; side < 2; ++side) {
        look(side, layer);
        Object* collider = g_touched[side].collider.get();
        if (isAlive(collider)) {
            api.Grabber_OnTriggerStay(self, collider); // as if it were in front of the player
        }
    }
    g_originalUpdate(self, method);
    for (int side = 0; side < 2; ++side) {
        Object* collider = g_touched[side].collider.get();
        const bool offered = isAlive(collider) && unity::field<Object*>(self, api.grabber_collider) == collider;
        if (offered && !g_felt[side]) {
            haptics::pulse(side, 0.2f, 15);
            LOG_INFO("The %s hand touches '%s'", side == 0 ? "left" : "right",
                     il2cpp::toUtf8(api.Object_get_name(collider)).c_str());
        }
        g_felt[side] = offered;
    }
}

} // namespace

bool install() {
    return hook("Grabber.CalculateTargetScore", api.Grabber_CalculateTargetScore.address(), &hookedScore,
                &g_originalScore) &&
           hook("Grabber.Update", api.Grabber_Update.address(), &hookedUpdate, &g_originalUpdate);
}

void placed(const aim::Hand (&hands)[2]) {
    for (int side = 0; side < 2; ++side) {
        const bool busy = side == 0 && (reload::handBusy() || two_hands::holding());
        if (hands[side].bone == nullptr || !hands[side].tracked || busy || !gameplay::playing()) {
            continue;
        }
        const float way = side == 0 ? 1.0f : -1.0f;
        const Pose bone{api.Transform_get_position(hands[side].bone), api.Transform_get_rotation(hands[side].bone)};
        const Vec3 palm = (bone * Pose{kPalm * way, {}}).position;
        const double passed = nowMs() - g_placed[side];
        const Vec3 speed = passed > 1 && passed < kFreshMs ? (palm - g_palm[side]) * static_cast<float>(1000 / passed) : Vec3{};
        g_speed[side] = (g_speed[side] + speed) * 0.5f; // tracking trembles
        g_palm[side] = palm;
        g_tips[side] = (bone * Pose{kFingers * way, {}}).position;
        g_placed[side] = nowMs();
    }
}

bool touching(int side) {
    return g_felt[side] && nowMs() - g_placed[side] < kFreshMs;
}

Vec3 speed(int side) {
    return nowMs() - g_placed[side] < kFreshMs ? g_speed[side] : Vec3{};
}

void palm(int side, Vec3& place) {
    if (nowMs() - g_placed[side] < kFreshMs) {
        place = g_palm[side];
    }
}

} // namespace sonsvr::reach
