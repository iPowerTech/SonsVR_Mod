#include "two_hands.h"

#include "clock.h"
#include "grasp.h"
#include "hands.h"
#include "haptics.h"
#include "log.h"
#include "solid.h"

#include <algorithm>
#include <cmath>

namespace sonsvr::two_hands {

namespace {

constexpr Vec3 kRightPalm{0, -0.09f, 0.03f}; // seen from the bone of the right hand
constexpr float kReach = 0.12f;  // metres between the palm and the shaft
constexpr float kApart = 0.09f;  // between the middles of the two hands
constexpr float kButt = 0.03f, kHead = 0.08f; // the ends of the shaft no hand goes to
constexpr float kLetGo = 0.25f;  // the hand has left the end of the shaft
constexpr float kNearest = 0.06f; // hands closer than this say nothing about a direction
constexpr double kTurnMs = 120;  // to settle into the new direction, and back
constexpr double kFreshMs = 200;

struct Line {
    Vec3 butt, along; // seen from the bone of the right hand
    float length = 0, right = 0; // metres from the butt, `right` to the middle of the right hand
    float from = 0, to = 0;      // where the left hand may be
};

Line g_line;
Vec3 g_aside; // from the middle of the model to the shaft in the hand
bool g_known = false, g_holding = false;
const il2cpp::Object* g_item = nullptr; // only compared
float g_at = 0;     // metres from the butt to the left hand
float g_beyond = 0; // how far the hand of the player is past the end
Quat g_turn;        // what both hands add to the rotation of the right one
float g_weight = 0;
double g_last = 0, g_placed = -1e9;
Pose g_right;       // the bone as last placed
il2cpp::Object* g_rightBone = nullptr; // of this frame
Vec3 g_leftPalm;    // of the player
bool g_leftSeen = false;

// Which part of what the right hand holds is there to be held by the other one.
bool measure() {
    const hands::SecondHand room = hands::secondHand();
    solid::Shaft shaft;
    if (room == hands::SecondHand::None || !solid::shaft(shaft)) {
        return false;
    }
    Line line;
    line.butt = shaft.butt;
    line.length = length(shaft.head - shaft.butt);
    line.along = normalized(shaft.head - shaft.butt);
    // The model only tells how the shaft lies. Where it goes through the hand is known from the fingers around it.
    Vec3 middle;
    if (!g_holding) {
        g_aside = {};
        if (grasp::around(1, g_rightBone, middle)) {
            const Vec3 way = middle - line.butt;
            g_aside = way - line.along * dot(way, line.along);
        }
    }
    line.butt = line.butt + g_aside;
    line.right = dot(kRightPalm - line.butt, line.along);
    line.from = kButt;
    line.to = line.length - kHead;
    if (room == hands::SecondHand::Behind) {
        line.to = std::min(line.to, line.right);
    }
    g_line = line;
    return line.from <= line.right - kApart || line.to >= line.right + kApart;
}

// The free place nearest to this one, on the same side of the right hand if there is room.
float freePlace(float at) {
    const bool behind = g_line.from <= g_line.right - kApart, ahead = g_line.to >= g_line.right + kApart;
    if (ahead && (at >= g_line.right || !behind)) {
        return std::clamp(at, g_line.right + kApart, g_line.to);
    }
    return std::clamp(at, g_line.from, g_line.right - kApart);
}

void letGo(const char* why) {
    if (g_holding) {
        g_holding = false;
        LOG_INFO("Left hand off the weapon%s", why);
    }
}

} // namespace

bool grab() {
    if (g_holding || !g_known || !g_leftSeen || nowMs() - g_placed > kFreshMs || hands::itemIn(0) != nullptr) {
        return false;
    }
    const Vec3 palm = (inverse(g_right) * Pose{g_leftPalm, {}}).position;
    const float at = freePlace(dot(palm - g_line.butt, g_line.along));
    const float away = length(palm - (g_line.butt + g_line.along * at));
    if (away > kReach) {
        return false;
    }
    g_holding = true;
    g_at = at;
    g_beyond = 0;
    g_item = hands::itemIn(1);
    haptics::pulse(0, 0.4f, 25);
    LOG_INFO("Left hand on the weapon, %.0f cm %s the right one", std::abs(at - g_line.right) * 100,
             at > g_line.right ? "ahead of" : "behind");
    return true;
}

void update(bool gripHeld) {
    if (!g_holding) {
        return;
    }
    if (!gripHeld) {
        letGo("");
    } else if (!g_known || hands::itemIn(1) != g_item || hands::itemIn(0) != nullptr) {
        letGo(", which has changed");
    } else if (nowMs() - g_placed > kFreshMs) {
        letGo(", the hands are not to be seen");
    } else if (g_beyond > kLetGo) {
        letGo(", past its end");
        haptics::pulse(0, 0.3f, 20);
    }
}

bool holding() {
    return g_holding;
}

void steady(aim::Hand& right, const aim::Hand& left) {
    const double now = nowMs();
    const float step = static_cast<float>(std::min(now - g_last, 100.0) / kTurnMs);
    g_last = now;
    g_leftSeen = left.tracked && left.bone != nullptr;
    g_leftPalm = left.controller;
    g_rightBone = right.tracked ? right.bone : nullptr;
    if (!right.tracked || right.bone == nullptr) {
        g_known = false;
        g_weight = 0;
        return;
    }
    g_known = measure();
    const bool both = g_holding && g_known && g_leftSeen;
    g_weight = std::clamp(g_weight + (both ? step : -step), 0.0f, 1.0f);
    if (g_weight <= 0) {
        return;
    }
    const Quat alone = right.wrist.rotation;
    const Vec3 palm = right.wrist.position + rotate(alone, kRightPalm);
    if (both && length(left.controller - palm) > kNearest) {
        const float side = g_at > g_line.right ? 1.0f : -1.0f;
        // The shaft lies a little beside the palm, so the direction depends on the rotation that is looked for.
        const Vec3 beside = g_line.butt + g_line.along * g_line.right - kRightPalm;
        Quat turned = alone * g_turn;
        Vec3 across;
        for (int i = 0; i < 3; ++i) {
            across = left.controller - (palm + rotate(turned, beside));
            turned = turnBetween(rotate(alone, g_line.along), across * side) * alone;
        }
        g_turn = conjugate(alone) * turned;
        const float wanted = g_line.right + side * length(across);
        g_at = side > 0 ? std::clamp(wanted, std::min(g_line.right + kApart, g_line.to), g_line.to)
                        : std::clamp(wanted, g_line.from, std::max(g_line.right - kApart, g_line.from));
        g_beyond = side > 0 ? wanted - g_line.to : g_line.from - wanted;
    }
    right.wrist.rotation = alone * blend({}, g_turn, g_weight);
    right.wrist.position = palm - rotate(right.wrist.rotation, kRightPalm);
}

bool attach(const Pose& right, aim::Hand& left) {
    g_right = right;
    g_placed = nowMs();
    if (!g_holding || !g_known || !left.tracked) {
        return false;
    }
    // The game has laid the shaft into the right hand, for each weapon as thick as it is. It lies in the left one the
    // same way. The bones of the two hands see the same thing with all axes the other way round.
    const Vec3 hold = (g_line.butt + g_line.along * g_line.right) * -1.0f;
    const Vec3 along = rotate(right.rotation, g_line.along);
    const Vec3 across = rotate(left.wrist.rotation, g_line.along * -1.0f);
    left.wrist.rotation = turnBetween(across, dot(across, along) < 0 ? along * -1.0f : along) * left.wrist.rotation;
    left.wrist.position =
        (right * Pose{g_line.butt + g_line.along * g_at, {}}).position - rotate(left.wrist.rotation, hold);
    return true;
}

void fingers(il2cpp::Object* leftBone) {
    grasp::close(0, leftBone, nullptr, true, g_holding ? g_rightBone : nullptr);
}

Vec3 headVelocity(const xr::Hand& right, const xr::Hand& left) {
    constexpr float kShortest = 0.12f, kFurthest = 0.6f; // a hand further along would not swing a weapon faster
    const float between = g_at - g_line.right;
    const float reach = std::clamp(g_line.length - g_line.right, 0.0f, kFurthest);
    const float share = reach / std::copysign(std::max(std::abs(between), kShortest), between);
    return right.velocity + (left.velocity - right.velocity) * share;
}

} // namespace sonsvr::two_hands
