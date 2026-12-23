#include "player.h"

#include "clock.h"
#include "config.h"
#include "gameplay.h"
#include "hook.h"
#include "inventory.h"
#include "log.h"
#include "pointer.h"
#include "simulator.h"
#include "solid.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sonsvr::player {

namespace {

using il2cpp::MethodInfo;
using il2cpp::Object;
using il2cpp::Ref;
using unity::api;
using unity::isAlive;

constexpr float kBodySpeed = 720.0f;    // degrees per second
constexpr int kTurnFrames = 20;         // frames in which a turn asked for takes the body along
constexpr float kSnapStick = 0.7f, kStickRest = 0.2f;
constexpr float kCut = 5.0f;            // metres in one frame: the game has moved on to another place
constexpr int kBendTowardsGoal = 4;

// The hands were lined up with this skeleton for the pose SteamVR gives to a Touch controller, and the
// other controllers follow the same convention. These bring the standard OpenXR grip pose to it, from the
// offsets in the controller models of SteamVR: 10 cm along the handle and 20.6 degrees of tilt.
constexpr float kGripTilt = 20.6f;
constexpr Vec3 kGripOrigin{0.007f, -0.0018f, -0.1019f}; // in the SteamVR pose; x is mirrored on the right
constexpr float kPalmLeft = 140.0f, kPalmRight = -40.0f; // degrees of pitch from there to the hand bone

View g_view = View::Other;
float g_yaw = 0;    // heading of the tracking space in the world
float g_facing = 0; // heading of the head in the world, last frame
Vec3 g_neutral;     // where the head was when the view was centred
Vec3 g_origin;      // where that is in the world
bool g_haveNeutral = false, g_alignYaw = true, g_keepFacing = false, g_snapReady = true;
bool g_holding = false;
Vec3 g_lastCameraPosition;

Ref g_player, g_character, g_anchor; // game object, controller, transform the camera hangs from
Ref g_rotators[2];

int g_turnFrames = 0;
bool g_shouldersLead = false, g_bodyDone = false, g_lastFollow = false;
Vec2 g_walk;
bool g_wasRunning = false;

// Arms
using LateUpdateFunction = void (*)(Object*, const MethodInfo*);
LateUpdateFunction g_originalLateUpdate = nullptr;
Ref g_biped, g_elbows[2];
bool g_driving = false;
double g_lastPlace = 0;

// Hidden body
Ref g_hiddenRenderers;
std::vector<int> g_hidden; // indexes that were visible
bool g_bodyHidden = false, g_packExcluded = false;

Object* transformOf(Object* component) { return api.Component_get_transform(component); }

Vec3 clampedOffset(Vec3 tracked) {
    const Vec3 offset = tracked - g_neutral;
    const float distance = length(offset);
    return distance > g_config.positionalRange ? offset * (g_config.positionalRange / distance) : offset;
}

Pose headInWorld(const Pose& tracked) {
    const Quat heading = fromYaw(g_yaw);
    return {g_origin + rotate(heading, clampedOffset(tracked.position)), heading * tracked.rotation};
}

void updateOrigin() {
    // The camera itself is written every frame, so what it hangs from is the only clean reference.
    if (isAlive(g_anchor.get())) {
        g_origin = api.Transform_get_position(g_anchor.get()) + Vec3{0, g_config.eyeHeight, 0} +
                   rotate(fromYaw(g_yaw), {g_config.viewSideways, 0, g_config.viewForward});
    }
}

void turn(const xr::Frame& frame, const Situation& now) {
    if (now.menu || now.settings || gameplay::stickIsBuilding(frame)) {
        return;
    }
    const float x = frame.hands[gameplay::mainHand()].stick.x;
    if (g_config.smoothTurn) {
        if (std::abs(x) > kStickRest) {
            g_yaw = wrapDegrees(g_yaw + x * g_config.smoothSpeed * now.dt);
            g_turnFrames = kTurnFrames;
        }
    } else if (std::abs(x) > kSnapStick) {
        if (g_snapReady) {
            g_snapReady = false;
            g_yaw = wrapDegrees(g_yaw + (x > 0 ? g_config.snapAngle : -g_config.snapAngle));
            g_turnFrames = kTurnFrames;
        }
    } else if (std::abs(x) < kStickRest) {
        g_snapReady = true;
    }
}

// The line between the hands stands in for the shoulders: it turns with the body and not with the head.
bool shoulderAngle(const xr::Frame& frame, float& angle) {
    if (!frame.hands[0].valid || !frame.hands[1].valid) {
        return false;
    }
    Vec3 across = frame.hands[1].grip.position - frame.hands[0].grip.position;
    across.y = 0;
    if (length(across) < g_config.handSeparation) {
        return false;
    }
    angle = std::abs(wrapDegrees(yawOf(lookAlong(cross(across, {0, 1, 0}))) - yawOf(frame.head.rotation)));
    return true;
}

// Looking around must not swivel the character, and neither must anything while the game is animating it.
bool bodyFollows(const xr::Frame& frame) {
    bool follow = true;
    const char* reason = "always on";
    float angle = 0;
    if (g_turnFrames > 0) {
        --g_turnFrames;
        reason = "turned with the stick";
    } else if (isAlive(g_character.get()) && !api.Behaviour_get_enabled(g_character.get())) {
        follow = false;
        reason = "the game is moving the character";
    } else if (isAlive(g_anchor.get()) && rotate(api.Transform_get_rotation(g_anchor.get()), {0, 1, 0}).y <
                                              std::cos(g_config.maxBodyTilt * kDegrees)) {
        follow = false;
        reason = "the character is not upright";
    } else if (!g_config.bodyFollowsHead) {
        if (std::hypot(g_walk.x, g_walk.y) >= 0.15f) {
            reason = "walking";
        } else if (shoulderAngle(frame, angle)) {
            g_shouldersLead = angle < (g_shouldersLead ? g_config.shoulderRelease : g_config.shoulderAlign);
            follow = g_shouldersLead;
            reason = follow ? "the shoulders turned too" : "only the head turned";
        } else {
            follow = g_shouldersLead = false;
            reason = "standing still, hands not readable";
        }
    }
    if (follow != g_lastFollow) {
        g_lastFollow = follow;
        LOG_INFO("Body follows the head: %s (%s)", follow ? "yes" : "no", reason);
    }
    return follow;
}

void alignBody(const xr::Frame& frame, float dt) {
    if (!isAlive(g_player.get()) || !bodyFollows(frame)) {
        return;
    }
    Object* transform = api.GameObject_get_transform(g_player.get());
    const float current = yawOf(api.Transform_get_rotation(transform));
    const float target = g_yaw + yawOf(frame.head.rotation);
    const float step = kBodySpeed * dt;
    api.Transform_set_rotation(transform, fromYaw(current + std::clamp(wrapDegrees(target - current), -step, step)));
}

// The character carries a complete arm solver that the game leaves switched off.
void findArms() {
    if (isAlive(g_biped.get()) || !isAlive(g_player.get())) {
        return;
    }
    static int countdown = 0;
    if (--countdown > 0) {
        return;
    }
    countdown = 60;
    Object* biped = api.GameObject_GetComponentInChildren(g_player.get(), api.BipedIK, true);
    if (!isAlive(biped)) {
        return;
    }
    g_biped.set(biped);
    LOG_INFO("Arm solver found");
}

void setArm(Object* solver, Object* goal, const xr::Hand& hand, const Pose& toWorld, bool left) {
    const float weight = hand.valid ? g_config.armStrength : 0.0f; // untracked: back to the animation
    unity::field<float>(solver, api.ik_positionWeight) = weight;
    unity::field<float>(solver, api.ik_rotationWeight) = weight;
    if (!hand.valid) {
        return;
    }
    const Vec3 origin{left ? kGripOrigin.x : -kGripOrigin.x, kGripOrigin.y, kGripOrigin.z};
    const Pose gripInDevice{origin, fromEuler(-kGripTilt, 0, 0)};
    const Pose target = toWorld * hand.grip * inverse(gripInDevice);
    const Quat adjust = left ? fromEuler(g_config.leftPitch, g_config.leftYaw, g_config.leftRoll)
                             : fromEuler(g_config.rightPitch, g_config.rightYaw, g_config.rightRoll);
    unity::field<Vec3>(solver, api.ik_position) = target.position;
    unity::field<Quat>(solver, api.ik_rotation) =
        target.rotation * fromEuler(left ? kPalmLeft : kPalmRight, 0, 0) * adjust;
    unity::field<int>(solver, api.ik_bendModifier) = kBendTowardsGoal;
    unity::field<float>(solver, api.ik_bendModifierWeight) = g_config.elbowWeight;
    il2cpp::setReference(solver, api.ik_bendGoal, goal);
}

// A point for each elbow to reach for, out to the side of the shoulder and a little back and down.
Object* placeElbow(int side, Object* upperArm) {
    if (!isAlive(g_elbows[side].get())) {
        Object* object = il2cpp::newObject(api.GameObject);
        api.GameObject_ctor(object, unity::text(side == 0 ? "SonsVR left elbow" : "SonsVR right elbow"));
        api.Object_DontDestroyOnLoad(object);
        g_elbows[side].set(api.GameObject_get_transform(object));
    }
    const Quat body = api.Transform_get_rotation(api.GameObject_get_transform(g_player.get()));
    const Vec3 offset{side == 0 ? -g_config.elbowOutward : g_config.elbowOutward, -g_config.elbowDown,
                      -g_config.elbowBack};
    api.Transform_set_position(g_elbows[side].get(), api.Transform_get_position(upperArm) + rotate(body, offset));
    return g_elbows[side].get();
}

// What the hand holds may have to stay outside of something.
void holdItem(int side, Object* solver, Object* references, Object* upperArm, bool tracked) {
    Object* foreArm = unity::field<Object*>(references, side == 0 ? api.references_leftForearm : api.references_rightForearm);
    Object* bone = unity::field<Object*>(references, side == 0 ? api.references_leftHand : api.references_rightHand);
    if (!tracked || !isAlive(foreArm) || !isAlive(bone)) {
        solid::letGo(side);
        return;
    }
    // No further than the arm goes: the item is measured where it will be seen.
    const Vec3 shoulder = api.Transform_get_position(upperArm), elbow = api.Transform_get_position(foreArm);
    const float arm = length(elbow - shoulder) + length(api.Transform_get_position(bone) - elbow);
    Pose hand{unity::field<Vec3>(solver, api.ik_position), unity::field<Quat>(solver, api.ik_rotation)};
    const Vec3 out = hand.position - shoulder;
    if (length(out) > arm) {
        hand.position = shoulder + out * (arm / length(out));
    }
    hand = solid::hold(side, hand, bone, g_player.get());
    unity::field<Vec3>(solver, api.ik_position) = hand.position;
    unity::field<Quat>(solver, api.ik_rotation) = hand.rotation;
}

void driveArms(Object* biped, const xr::Frame& frame) {
    Object* solvers = unity::field<Object*>(biped, api.biped_solvers);
    Object* references = unity::field<Object*>(biped, api.biped_references);
    if (solvers == nullptr || references == nullptr) {
        return;
    }
    const Pose toWorld = headInWorld(frame.head) * inverse(frame.head);
    const int solverOffsets[2] = {api.solvers_leftHand, api.solvers_rightHand};
    const int armOffsets[2] = {api.references_leftUpperArm, api.references_rightUpperArm};
    for (int i = 0; i < 2; ++i) {
        Object* solver = unity::field<Object*>(solvers, solverOffsets[i]);
        Object* upperArm = unity::field<Object*>(references, armOffsets[i]);
        if (solver != nullptr && isAlive(upperArm)) {
            setArm(solver, placeElbow(i, upperArm), frame.hands[i], toWorld, i == 0);
            holdItem(i, solver, references, upperArm, frame.hands[i].valid);
        }
    }
}

// The arms are solved after the animation and before the skin is computed, which is long before the frame
// is rendered. So the body and the hands are placed here, with the poses predicted for this frame.
void hookedLateUpdate(Object* self, const MethodInfo* method) {
    if (g_driving && self == g_biped.get() && nowMs() - g_lastPlace < 500) {
        xr::Frame frame;
        if (simulator::active() || simulator::overHeadset() ? simulator::predict(frame) : xr::predict(frame)) {
            alignBody(frame, static_cast<float>(std::min(nowMs() - g_lastPlace, 100.0) * 0.001));
            g_bodyDone = true;
            updateOrigin();
            driveArms(self, frame);
        }
    }
    g_originalLateUpdate(self, method);
}

void switchArms(bool on) {
    if (isAlive(g_biped.get()) && api.Behaviour_get_enabled(g_biped.get()) != on) {
        api.Behaviour_set_enabled(g_biped.get(), on);
        LOG_INFO("Arms follow the controllers: %s", on ? "yes" : "no");
    }
}

void switchMouseLook(bool on) {
    for (Ref& rotator : g_rotators) {
        if (isAlive(rotator.get()) && api.Behaviour_get_enabled(rotator.get()) != on) {
            api.Behaviour_set_enabled(rotator.get(), on);
        }
    }
}

void showBody() {
    if (!g_bodyHidden) {
        return;
    }
    g_bodyHidden = false;
    auto* list = reinterpret_cast<il2cpp::Array*>(g_hiddenRenderers.get());
    for (int index : g_hidden) {
        if (isAlive(il2cpp::arrayItem(list, index))) {
            api.Renderer_set_enabled(il2cpp::arrayItem(list, index), true);
        }
    }
    g_hidden.clear();
    g_hiddenRenderers.set(nullptr);
}

// Everything under the player except the backpack, which hangs there too.
void hideBody(bool inventory) {
    Object* pack = inventory::pack();
    if (g_bodyHidden && inventory && pack != nullptr && !g_packExcluded) {
        showBody();
    }
    if (g_bodyHidden || !isAlive(g_player.get()) || (inventory && pack == nullptr)) {
        return;
    }
    auto* list = api.GameObject_GetComponentsInChildren(g_player.get(), api.Renderer, true);
    if (list == nullptr) {
        return;
    }
    g_bodyHidden = true;
    g_packExcluded = pack != nullptr;
    g_hiddenRenderers.set(reinterpret_cast<Object*>(list));
    for (int i = 0; i < il2cpp::arrayLength(list); ++i) {
        Object* renderer = il2cpp::arrayItem(list, i);
        if (isAlive(renderer) && api.Renderer_get_enabled(renderer) &&
            (pack == nullptr || !api.Transform_IsChildOf(transformOf(renderer), pack))) {
            api.Renderer_set_enabled(renderer, false);
            g_hidden.push_back(i);
        }
    }
    LOG_INFO("Body hidden, %zu parts", g_hidden.size());
}

void findPlayer() {
    Object* player = api.LocalPlayer_get_GameObject();
    if (player != g_player.get()) {
        g_player.set(player);
        g_biped.set(nullptr);
        LOG_INFO("Player %s", isAlive(player) ? "found" : "missing");
    }
    g_character.set(api.LocalPlayer_get_FpCharacter());
    g_rotators[0].set(api.LocalPlayer_get_MainRotator());
    g_rotators[1].set(api.LocalPlayer_get_CamRotator());
}

void placeFirstPerson(xr::Frame& frame, Object* camera, const Situation& now) {
    g_driving = g_config.arms;
    findArms();
    switchArms(g_config.arms);
    switchMouseLook(false);
    if (!g_bodyDone) {
        alignBody(frame, now.dt);
    }
    updateOrigin();
    // The key alone would switch running on and off by turns when the game is set to a sprint toggle. This
    // is the override the game has for itself.
    const bool running = gameplay::running();
    if ((running || g_wasRunning) && isAlive(g_character.get())) {
        api.FirstPersonCharacter_SetRunning(g_character.get(), running);
    }
    g_wasRunning = running;
    const Pose head = headInWorld(frame.head);
    Object* transform = transformOf(camera);
    api.Transform_set_position(transform, head.position);
    api.Transform_set_rotation(transform, head.rotation);

    // The book is a thing in the world and is pointed at like one.
    const xr::Hand& hand = frame.hands[pointer::activeHand()];
    if (now.bag && !now.menu && !now.settings) {
        inventory::reach(frame, camera, head * inverse(frame.head));
    } else if (now.cursor && !now.menu && !now.settings) {
        inventory::point(frame, camera, head * inverse(frame.head));
    } else if (now.menu && hand.valid) {
        inventory::castFrom(camera, head * inverse(frame.head) * hand.aim);
    } else {
        inventory::castFromMouse();
    }
}

// Position only: the camera of a cutscene may tumble, and turning the world around a head that is not
// moving is unpleasant. While a menu is up the viewpoint stands still, because the title screen flies its
// camera slowly over the island and would drag the player along.
void placeOther(Object* camera, bool menu) {
    const Vec3 at = api.Transform_get_position(transformOf(camera));
    const bool cut = length(at - g_lastCameraPosition) > kCut;
    g_lastCameraPosition = at;
    if (!menu) {
        g_holding = false;
        g_origin = at;
    } else if (!g_holding || cut) {
        g_holding = true;
        g_origin = at + Vec3{0, g_config.menuRaise, 0};
        LOG_INFO("Viewpoint held at %.1f, %.1f, %.1f while the menu is up", at.x, at.y, at.z);
    }
}

} // namespace

bool installHooks() {
    return hook("SolverManager.LateUpdate", api.SolverManager_LateUpdate.address(), &hookedLateUpdate,
                &g_originalLateUpdate);
}

void bind(Object* camera, View view) {
    const bool samePlace = view != View::Other && g_view != View::Other; // backpack opened or closed
    g_view = view;
    g_alignYaw = true;
    g_keepFacing = false;
    g_holding = false;
    if (!samePlace) {
        g_haveNeutral = false;
    }
    if (view == View::Other) {
        letGo();
        return;
    }
    findPlayer();
    if (view == View::FirstPerson) {
        g_anchor.set(api.Transform_get_parent(transformOf(camera)));
    }
}

// In play the player goes on looking the same way; a camera of the game decides for itself what is ahead.
void recentre() {
    g_haveNeutral = false;
    g_alignYaw = true;
    g_keepFacing = g_view == View::FirstPerson;
}

Pose place(xr::Frame& frame, Object* camera, const Situation& now) {
    if (!g_haveNeutral) {
        g_haveNeutral = true;
        g_neutral = frame.head.position;
        LOG_INFO("View centred, head at %.2f m", g_neutral.y);
    }
    if (g_alignYaw) {
        g_alignYaw = false;
        const float ahead = g_keepFacing ? g_facing : yawOf(api.Transform_get_rotation(transformOf(camera)));
        g_keepFacing = false;
        g_yaw = wrapDegrees(ahead - yawOf(frame.head.rotation));
    }
    g_walk = now.menu || now.settings ? Vec2{} : frame.hands[1 - gameplay::mainHand()].stick;
    turn(frame, now);

    if (now.view != View::Inventory) {
        inventory::close();
    }
    switch (now.view) {
    case View::FirstPerson:
        placeFirstPerson(frame, camera, now);
        break;
    case View::Inventory:
        g_driving = false;
        break;
    case View::Other:
        placeOther(camera, now.menu);
        break;
    }
    const Pose head = headInWorld(frame.head);
    g_facing = yawOf(head.rotation);
    if (now.view == View::Inventory) {
        inventory::update(frame, camera, g_player.get(), head * inverse(frame.head), head);
    }

    const bool hideForInventory = now.view == View::Inventory && g_config.inventoryHideBody;
    if (hideForInventory || (now.settings && now.view != View::Other)) {
        hideBody(now.view == View::Inventory);
    } else {
        showBody();
    }
    g_bodyDone = false;
    g_lastPlace = nowMs();
    return head;
}

void letGo() {
    g_driving = false;
    inventory::close();
    inventory::castFromMouse();
    showBody();
    switchArms(false);
    switchMouseLook(true);
}

} // namespace sonsvr::player
