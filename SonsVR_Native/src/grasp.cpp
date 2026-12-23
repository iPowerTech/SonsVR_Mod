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
constexpr const char* kNames[kFingers] = {"LeftHandThumb", "LeftHandIndex", "LeftHandMiddle", "LeftHandRing",
                                          "LeftHandPinky"};
// The joints of an open hand, each seen from the one before. They bend about z.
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

Ref g_hand;
// The joints, and the bones that keep the knuckles full: they turn back half of what the joint bends.
Bone g_joints[kFingers][kJoints], g_knuckles[kFingers][kJoints];
Grip g_grip{};
float g_weight = 0;
double g_last = 0;

void find(Object* hand) {
    g_hand.set(hand);
    auto* all = api.GameObject_GetComponentsInChildren(api.Component_get_gameObject(hand), api.Transform, true);
    for (int f = 0; f < kFingers; ++f) {
        for (int j = 0; j < kJoints; ++j) {
            for (Bone* bone : {&g_joints[f][j], &g_knuckles[f][j]}) {
                bone->transform.set(nullptr);
                bone->moved = false;
            }
        }
    }
    int found = 0;
    for (int i = 0; all != nullptr && i < il2cpp::arrayLength(all); ++i) {
        Object* transform = il2cpp::arrayItem(all, i);
        const std::string name = il2cpp::toUtf8(api.Object_get_name(transform));
        for (int f = 0; f < kFingers; ++f) {
            for (int j = 0; j < kJoints; ++j) {
                if (name == kNames[f] + std::to_string(j + 1)) {
                    g_joints[f][j].transform.set(transform);
                    ++found;
                } else if (f > 0 && name == std::string(kNames[f]) + "Helper" + std::to_string(j + 4)) {
                    g_knuckles[f][j].transform.set(transform);
                }
            }
        }
    }
    LOG_INFO("Fingers of the left hand: %d joints", found);
}

float bendOf(Quat joint) { // degrees about z
    return 2.0f * std::atan2(joint.z, joint.w) / kDegrees;
}

} // namespace

void close(Object* hand, const Grip* grip) {
    const float step = static_cast<float>(std::min(nowMs() - g_last, 100.0) / kCloseMs);
    g_last = nowMs();
    if (grip != nullptr) {
        g_grip = *grip;
    }
    const float before = g_weight;
    g_weight = std::clamp(g_weight + (grip != nullptr ? step : -step), 0.0f, 1.0f);
    if (!isAlive(hand) || (before <= 0 && g_weight <= 0)) {
        return;
    }
    if (g_hand.get() != hand) {
        find(hand);
    }
    for (int f = 0; f < kFingers; ++f) {
        const float* bends = f == 0 ? g_grip.thumb : f == 1 ? g_grip.index : g_grip.others;
        for (int j = 0; j < kJoints; ++j) {
            if (g_weight <= 0) {
                g_joints[f][j].giveBack();
                g_knuckles[f][j].giveBack();
                continue;
            }
            const Quat joint = kOpen[f][j] * fromEuler(0, 0, -bends[j]);
            g_joints[f][j].bend(joint, g_weight);
            g_knuckles[f][j].bend(fromEuler(0, 0, -0.5f * bendOf(joint)), g_weight);
        }
    }
}

} // namespace sonsvr::grasp
