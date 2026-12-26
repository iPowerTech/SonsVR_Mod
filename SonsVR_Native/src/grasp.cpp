#include "grasp.h"

#include "clock.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace sonsvr::grasp {

namespace {

using il2cpp::Object;
using il2cpp::Ref;
using unity::api;
using unity::isAlive;

constexpr double kCloseMs = 120;
constexpr int kFingers = 5, kJoints = 3;
constexpr int kIndex = 1, kMiddle = 2;
constexpr const char* kSides[2] = {"LeftHand", "RightHand"};
constexpr const char* kNames[kFingers] = {"Thumb", "Index", "Middle", "Ring", "Pinky"};
// An empty hand: at rest, and what the trigger and the grip add. The thumb goes with whichever is pressed more.
constexpr float kRest[kFingers][kJoints] = {{0, 5, 5}, {8, 12, 8}, {12, 15, 10}, {14, 17, 10}, {14, 17, 10}};
constexpr float kFist[kFingers][kJoints] = {{12, 25, 30}, {55, 75, 45}, {55, 75, 45}, {55, 75, 45}, {50, 75, 45}};
constexpr float kFollowMs = 40; // the fingers of the player are not seen, only the buttons, which come in steps
// The joints of an open hand, each seen from the one before. They bend about z, on the right hand too.
constexpr Quat kOpen[kFingers][kJoints] = {
    {{-0.401f, -0.591f, 0.095f, 0.693f}, {0.003f, -0.007f, -0.228f, 0.974f}, {0.002f, -0.007f, -0.239f, 0.971f}},
    {{-0.042f, -0.103f, -0.047f, 0.993f}, {0.006f, 0.002f, -0.155f, 0.988f}, {0.022f, -0.028f, -0.238f, 0.971f}},
    {{0.010f, -0.056f, -0.128f, 0.990f}, {0.008f, 0.005f, -0.163f, 0.987f}, {0.015f, -0.033f, -0.220f, 0.975f}},
    {{0.071f, 0.023f, -0.139f, 0.987f}, {-0.006f, 0.005f, -0.164f, 0.986f}, {0.015f, -0.044f, -0.151f, 0.987f}},
    {{0.097f, 0.005f, -0.198f, 0.975f}, {0.007f, 0.005f, -0.248f, 0.969f}, {0.003f, 0.026f, -0.146f, 0.989f}},
};

// Not every animation writes every bone in every frame, so what the game had there is given back.
struct Bone {
    Ref transform;
    Quat rest, bent;
    bool moved = false;

    Quat local() const {
        Object* parent = api.Transform_get_parent(transform.get());
        return conjugate(api.Transform_get_rotation(parent)) * api.Transform_get_rotation(transform.get());
    }
    Quat toward(Quat to, float share) const {
        return moved ? blend(bent, to, share) : to;
    }
    void bend(Quat to, float weight) {
        if (!isAlive(transform.get())) {
            return;
        }
        const Quat now = local();
        if (!moved || angleBetween(now, bent) > 1e-2f) {
            rest = now;
        }
        moved = true;
        bent = blend(rest, to, weight);
        api.Transform_set_localRotation(transform.get(), bent);
    }
    void giveBack() {
        if (moved && isAlive(transform.get()) && angleBetween(local(), bent) <= 1e-2f) {
            api.Transform_set_localRotation(transform.get(), rest);
        }
        moved = false;
    }
};

struct Fingers {
    Ref hand;
    // The joints, and the bones that keep the knuckles full: they turn back half of what the joint bends.
    Bone joints[kFingers][kJoints], knuckles[kFingers][kJoints];
    Ref tips[kFingers];
    float bends[kFingers][kJoints] = {}; // degrees more than in an open hand
    float weight = 0;
    double last = 0;
    bool empty = false;
    float trigger = 0, squeeze = 0;

    void find(int side, Object* bone);
};
Fingers g_fingers[2];

void Fingers::find(int side, Object* bone) {
    hand.set(bone);
    auto* all = api.GameObject_GetComponentsInChildren(api.Component_get_gameObject(bone), api.Transform, true);
    for (int f = 0; f < kFingers; ++f) {
        tips[f].set(nullptr);
        for (int j = 0; j < kJoints; ++j) {
            for (Bone* part : {&joints[f][j], &knuckles[f][j]}) {
                part->transform.set(nullptr);
                part->moved = false;
            }
        }
    }
    int found = 0;
    for (int i = 0; all != nullptr && i < il2cpp::arrayLength(all); ++i) {
        Object* transform = il2cpp::arrayItem(all, i);
        const std::string name = il2cpp::toUtf8(api.Object_get_name(transform));
        for (int f = 0; f < kFingers; ++f) {
            const std::string finger = std::string(kSides[side]) + kNames[f];
            if (name == finger + std::to_string(kJoints + 1)) {
                tips[f].set(transform);
            }
            for (int j = 0; j < kJoints; ++j) {
                if (name == finger + std::to_string(j + 1)) {
                    joints[f][j].transform.set(transform);
                    ++found;
                } else if (f > 0 && name == finger + "Helper" + std::to_string(j + 4)) {
                    knuckles[f][j].transform.set(transform);
                }
            }
        }
    }
    LOG_INFO("Fingers of the %s hand: %d joints", side == 0 ? "left" : "right", found);
}

float bendOf(Quat joint) { // degrees about z
    return 2.0f * std::atan2(joint.z, joint.w) / kDegrees;
}

} // namespace

void controls(int side, bool empty, float trigger, float squeeze) {
    Fingers& now = g_fingers[side];
    now.empty = empty;
    now.trigger = trigger;
    now.squeeze = squeeze;
}

bool around(int side, Object* hand, Vec3& middle) {
    constexpr float kWidest = 0.04f; // metres, half
    Fingers& now = g_fingers[side];
    if (now.hand.get() != hand) {
        now.find(side, hand);
    }
    Vec3 sum;
    for (const int f : {kIndex, kMiddle}) {
        Object* joints[3] = {now.joints[f][1].transform.get(), now.joints[f][2].transform.get(), now.tips[f].get()};
        Vec3 at[3];
        for (int i = 0; i < 3; ++i) {
            if (!isAlive(joints[i])) {
                return false;
            }
            at[i] = api.Transform_get_position(joints[i]);
        }
        // The middle of the circle through the three.
        const Vec3 u = at[1] - at[0], v = at[2] - at[0], w = cross(u, v);
        const float area = dot(w, w);
        if (area < 1e-12f) {
            return false;
        }
        const Vec3 way = (cross(w, u) * dot(v, v) + cross(v, w) * dot(u, u)) * (0.5f / area);
        if (length(way) > kWidest) {
            return false;
        }
        sum = sum + at[0] + way;
    }
    const Pose bone{api.Transform_get_position(hand), api.Transform_get_rotation(hand)};
    middle = (inverse(bone) * Pose{sum * 0.5f, {}}).position;
    return true;
}

void close(int side, Object* hand, const Grip* grip, bool free, Object* like) {
    Fingers &now = g_fingers[side], &other = g_fingers[1 - side];
    const float ms = static_cast<float>(std::min(nowMs() - now.last, 100.0));
    now.last = nowMs();
    like = isAlive(like) ? like : nullptr;
    const bool follows = grip == nullptr && like == nullptr && free && now.empty;
    const float before = now.weight;
    const float step = static_cast<float>(ms / kCloseMs);
    now.weight = std::clamp(before + (grip != nullptr || like != nullptr || follows ? step : -step), 0.0f, 1.0f);
    if (!isAlive(hand) || (before <= 0 && now.weight <= 0)) {
        return;
    }
    if (now.hand.get() != hand) {
        now.find(side, hand);
    }
    if (like != nullptr && other.hand.get() != like) {
        other.find(1 - side, like);
    }
    const float share = before <= 0 ? 1.0f : 1.0f - std::exp(-ms / kFollowMs);
    const float pressed[kFingers] = {std::max(now.trigger, now.squeeze), now.trigger, now.squeeze, now.squeeze, now.squeeze};
    for (int f = 0; f < kFingers; ++f) {
        const float* held = grip == nullptr ? nullptr : f == 0 ? grip->thumb : f == 1 ? grip->index : grip->others;
        for (int j = 0; j < kJoints; ++j) {
            Bone &joint = now.joints[f][j], &knuckle = now.knuckles[f][j];
            if (now.weight <= 0) {
                joint.giveBack();
                knuckle.giveBack();
                continue;
            }
            float& bends = now.bends[f][j];
            if (like != nullptr && isAlive(other.joints[f][j].transform.get())) {
                const Quat same = joint.toward(other.joints[f][j].local(), share);
                bends = -bendOf(conjugate(kOpen[f][j]) * same); // where they set out from once let go
                joint.bend(same, now.weight);
                if (isAlive(other.knuckles[f][j].transform.get())) {
                    knuckle.bend(knuckle.toward(other.knuckles[f][j].local(), share), now.weight);
                }
                continue;
            }
            if (held != nullptr || follows) {
                const float wanted = held != nullptr ? held[j] : kRest[f][j] + (kFist[f][j] - kRest[f][j]) * pressed[f];
                bends += (wanted - bends) * share;
            }
            const Quat to = kOpen[f][j] * fromEuler(0, 0, -bends);
            joint.bend(to, now.weight);
            knuckle.bend(fromEuler(0, 0, -0.5f * bendOf(to)), now.weight);
        }
    }
}

} // namespace sonsvr::grasp
