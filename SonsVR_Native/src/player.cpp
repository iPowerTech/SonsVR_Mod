#include "player.h"
#include "reach.h"
#include "reload.h"

#include "aim.h"
#include "building.h"
#include "carry.h"
#include "clock.h"
#include "config.h"
#include "gameplay.h"
#include "grasp.h"
#include "height.h"
#include "hook.h"
#include "inventory.h"
#include "log.h"
#include "pointer.h"
#include "simulator.h"
#include "solid.h"
#include "throwing.h"
#include "two_hands.h"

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

// The height of the head
constexpr float kLowestEyes = 0.25f;  // metres above the feet
float g_standing = 0;      // height of the tracking space at which the head is that of the standing character
float g_tall = 0;          // how far that is above the real floor
bool g_followDown = false; // the view goes as far down as the head does
bool g_lastSeated = false;

// Crouching because the player does. The game then lowers its camera, which the view must not do a second time.
height::Crouch g_crouch;
bool g_crouched = false;
bool g_ownDescent = false;           // of the character: the player went down first
float g_descentShown = 1;            // part of what the game lowers its camera by that is seen
float g_anchorAbove = kStandingAnchor; // as it is while the character stands

// Being moved without moving
float g_darkness = 0;
Vec3 g_lastFeet;

int g_turnFrames = 0;
bool g_shouldersLead = false, g_bodyDone = false, g_lastFollow = false;
Vec2 g_walk;
bool g_wasRunning = false;

// The body under the head
constexpr Vec3 kNeck{0, -0.10f, -0.08f}; // seen from the eyes
// The shoulders seen from the neck. Looking down they go back a little more, or one looks into the collar.
constexpr float kShouldersBelow = 0.36f, kShouldersBehind = 0.02f, kBehindLookingDown = 0.12f;
constexpr float kFarthestBody = 0.8f, kDeepestBody = 0.6f, kHighestBody = 0.1f; // metres
constexpr float kBodyFade = 5.0f; // per second, when the game takes the character over and gives it back
constexpr float kLongestArm = 0.4f, kArmStretch = 0.985f; // metres more than the arm has, part of it that is used
float g_bodyWeight = 0;

// A bone that is moved away from where the animation has it. Not every animation writes every bone in every frame, so
// it is put back before the next move.
struct MovedBone {
    Ref bone;
    Vec3 rest, moved; // in its parent

    void putBack() {
        if (isAlive(bone.get()) && length(api.Transform_get_localPosition(bone.get()) - moved) < 1e-5f) {
            api.Transform_set_localPosition(bone.get(), rest);
        }
        bone.set(nullptr);
    }
    void move(Object* transform, Vec3 offset) {
        bone.set(transform);
        rest = api.Transform_get_localPosition(transform);
        api.Transform_set_position(transform, api.Transform_get_position(transform) + offset);
        moved = api.Transform_get_localPosition(transform);
    }
};
MovedBone g_pelvis, g_shoulders[2], g_hands[2];

struct TurnedBone {
    Ref bone;
    Quat rest, turned; // in its parent

    static Quat local(Object* transform) {
        return conjugate(api.Transform_get_rotation(api.Transform_get_parent(transform))) *
               api.Transform_get_rotation(transform);
    }
    void putBack() {
        if (isAlive(bone.get()) && angleBetween(local(bone.get()), turned) < 1e-3f) {
            api.Transform_set_localRotation(bone.get(), rest);
        }
        bone.set(nullptr);
    }
    void turnInWorld(Object* transform, Quat to) {
        turn(transform, conjugate(api.Transform_get_rotation(api.Transform_get_parent(transform))) * to);
    }
    void turn(Object* transform, Quat to) {
        bone.set(transform);
        rest = local(transform);
        api.Transform_set_localRotation(transform, to);
        turned = to;
    }
};
TurnedBone g_foreArms[2][3]; // the forearm at the elbow, in the middle and at its end, for each side
TurnedBone g_legs[2][3];      // thigh, shin and foot, for each side
float g_rolls[2] = {};       // of the hands, in degrees, without a jump at half a turn

void putBonesBack() {
    carry::putBack();
    for (MovedBone* bone : {&g_hands[0], &g_hands[1], &g_shoulders[0], &g_shoulders[1], &g_pelvis}) {
        bone->putBack();
    }
    for (auto* bones : {&g_foreArms, &g_legs}) {
        for (auto& side : *bones) {
            for (TurnedBone& bone : side) {
                bone.putBack();
            }
        }
    }
}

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
    Vec3 offset = tracked - Vec3{g_neutral.x, g_standing, g_neutral.z};
    const float range = g_config.positionalRange, distance = std::hypot(offset.x, offset.z);
    if (distance > range) {
        offset.x *= range / distance;
        offset.z *= range / distance;
    }
    float lowest = -range;
    if (g_followDown && isAlive(g_player.get())) {
        const float feet = api.Transform_get_position(api.GameObject_get_transform(g_player.get())).y;
        lowest = std::min(lowest, feet + kLowestEyes - g_origin.y);
    }
    offset.y = std::clamp(offset.y, lowest, range);
    return offset;
}

Pose headInWorld(const Pose& tracked) {
    const Quat heading = fromYaw(g_yaw);
    return {g_origin + rotate(heading, clampedOffset(tracked.position)), heading * tracked.rotation};
}

float anchorAboveFeet() {
    return api.Transform_get_position(g_anchor.get()).y -
           api.Transform_get_position(api.GameObject_get_transform(g_player.get())).y;
}

// How far the game has its camera below where it is while the character stands.
float descent() {
    constexpr float kDeepest = 0.8f;
    if (!isAlive(g_anchor.get()) || !isAlive(g_player.get())) {
        return 0;
    }
    return std::clamp(g_anchorAbove - anchorAboveFeet(), 0.0f, kDeepest);
}

// From where the head of the player is that the character has its head at.
void measureHead(const xr::Frame& frame) {
    constexpr float kUsual = 1.6f, kSitting = 1.3f; // metres of the eyes above the floor
    const bool calibrated = g_view != View::Other && g_config.headsetHeight > 0 && frame.floorKnown;
    g_standing = calibrated ? frame.floor + g_config.headsetHeight : g_neutral.y;
    g_tall = frame.floorKnown ? g_standing - frame.floor : kUsual;
    // Someone sitting only bends over; the character then stays on its feet.
    g_followDown = g_view != View::Other && g_config.physicalCrouch && !g_config.seated && g_tall > kSitting;
}

void crouch(const xr::Frame& frame, const Situation& now) {
    constexpr float kSettled = 0.03f, kFade = 5.0f;  // metres, per second
    Object* character = g_character.get();
    if (!isAlive(character) || !isAlive(g_anchor.get()) || !isAlive(g_player.get())) {
        return;
    }
    bool& asked = unity::field<bool>(character, api.character_shouldCrouch);
    const bool active = unity::field<bool>(character, api.character_crouching);
    const float above = anchorAboveFeet();
    if (!active && !asked && std::abs(above - kStandingAnchor) < 0.1f) {
        g_anchorAbove = above;
    }
    const float down = descent();
    if (!now.menu && !now.settings) {
        const bool wanted = g_followDown && g_crouch.update(1 + (frame.head.position.y - g_standing) / g_tall);
        if (wanted != g_crouched) {
            g_crouched = wanted;
            LOG_INFO("The player %s, head %.2f m below standing", wanted ? "crouches" : "gets up",
                     g_standing - frame.head.position.y);
            if (!wanted) {
                api.FirstPersonCharacter_StandUp(character);
            } else if (down < kSettled) {
                g_ownDescent = true;
                g_descentShown = 0;
            }
        }
        if (wanted && !asked && api.FirstPersonCharacter_CanCrouch(character)) {
            asked = true;
        }
    }
    if (!g_crouched && !active && down < kSettled) {
        g_ownDescent = false;
        g_descentShown = 1;
    }
    // Under something low the character stays down, and so does the view.
    const bool stuck = !g_crouched && active && unity::field<bool>(character, api.character_noRoomToStand);
    const float target = g_ownDescent && !stuck ? 0.0f : 1.0f, step = kFade * now.dt;
    g_descentShown += std::clamp(target - g_descentShown, -step, step);
}

void updateOrigin() {
    // The camera itself is written every frame, so what it hangs from is the only clean reference.
    if (isAlive(g_anchor.get())) {
        const float up = g_config.eyeHeight + descent() * (1 - g_descentShown);
        g_origin = api.Transform_get_position(g_anchor.get()) + Vec3{0, up, 0} +
                   rotate(fromYaw(g_yaw), {g_config.viewSideways, 0, g_config.viewForward});
    }
}

// How dark the edges of the view should be: for as long as something other than the player moves the view.
float darkness(const xr::Frame& frame, const Situation& now) {
    constexpr float kFull = 2.0f, kIgnored = 0.3f;    // metres per second
    constexpr float kDarken = 6.0f, kLighten = 2.5f;  // per second
    if (now.view != View::FirstPerson || now.menu || !isAlive(g_player.get()) || now.dt <= 0) {
        return g_darkness = 0;
    }
    const Vec3 feet = api.Transform_get_position(api.GameObject_get_transform(g_player.get()));
    const float moved = length(feet - g_lastFeet), speed = moved < kCut ? moved / now.dt : 0;
    g_lastFeet = feet;
    float target = std::clamp((speed - kIgnored) / (kFull - kIgnored), 0.0f, 1.0f);
    const float push = std::abs(frame.hands[gameplay::mainHand()].stick.x);
    if (g_config.smoothTurn && g_turnFrames > 0 && push > kStickRest) {
        target = std::max(target, push);
    }
    g_darkness += std::clamp(target - g_darkness, -kLighten * now.dt, kDarken * now.dt);
    return g_darkness * g_config.darkEdges;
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
            g_darkness = std::max(g_darkness, 0.6f);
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

// Where the controller has the hand bone.
Pose wristOf(const xr::Hand& hand, const Pose& toWorld, bool left) {
    const Vec3 origin{left ? kGripOrigin.x : -kGripOrigin.x, kGripOrigin.y, kGripOrigin.z};
    const Pose gripInDevice{origin, fromEuler(-kGripTilt, 0, 0)};
    const Pose target = toWorld * hand.grip * inverse(gripInDevice);
    const Quat adjust = left ? fromEuler(g_config.leftPitch, g_config.leftYaw, g_config.leftRoll)
                             : fromEuler(g_config.rightPitch, g_config.rightYaw, g_config.rightRoll);
    return {target.position, target.rotation * fromEuler(left ? kPalmLeft : kPalmRight, 0, 0) * adjust};
}

void setArm(Object* solver, Object* goal, const aim::Hand& hand) {
    const float weight = hand.tracked ? g_config.armStrength : 0.0f; // untracked: back to the animation
    unity::field<float>(solver, api.ik_positionWeight) = weight;
    unity::field<float>(solver, api.ik_rotationWeight) = weight;
    if (!hand.tracked) {
        return;
    }
    unity::field<Vec3>(solver, api.ik_position) = hand.wrist.position;
    unity::field<Quat>(solver, api.ik_rotation) = hand.wrist.rotation;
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

// The game keeps the body well behind the camera, more so when looking down, and leaves it there when the player leans.
// The shoulders belong under the neck: that brings the belt within reach and lets the arms go as far as real ones.
struct Leg {
    Object* thigh = nullptr;
    Object* shin = nullptr;
    Object* foot = nullptr;
    Pose sole; // of the foot, as animated
};

// What the solver calls the calf is the foot, its own legs are of no use.
Leg findLeg(int side, Object* references) {
    Leg leg;
    leg.foot = unity::field<Object*>(references, side == 0 ? api.references_leftCalf : api.references_rightCalf);
    leg.shin = isAlive(leg.foot) ? api.Transform_get_parent(leg.foot) : nullptr;
    leg.thigh = isAlive(leg.shin) ? api.Transform_get_parent(leg.shin) : nullptr;
    if (isAlive(leg.thigh)) {
        leg.sole = {api.Transform_get_position(leg.foot), api.Transform_get_rotation(leg.foot)};
    }
    return leg;
}

// The hips have moved, the foot stays on the ground: the knee bends.
void bendLeg(int side, const Leg& leg, Vec3 goal, Vec3 ahead) {
    constexpr float kStraight = 0.999f, kAhead = 0.05f; // part of the length, metres
    const Vec3 hip = api.Transform_get_position(leg.thigh), knee = api.Transform_get_position(leg.shin);
    const float upper = length(knee - hip), lower = length(api.Transform_get_position(leg.foot) - knee);
    const Vec3 down = normalized(goal - hip);
    const float reach = std::clamp(length(goal - hip), std::abs(upper - lower) + 0.01f, (upper + lower) * kStraight);
    const Vec3 bent = knee - hip + ahead * kAhead; // a straight leg does not tell which way its knee goes
    const Vec3 out = normalized(bent - down * dot(bent, down));
    const float along = (upper * upper - lower * lower + reach * reach) / (2 * reach);
    const Vec3 newKnee = hip + down * along + out * std::sqrt(std::max(0.0f, upper * upper - along * along));

    g_legs[side][0].turnInWorld(leg.thigh, turnBetween(knee - hip, newKnee - hip) * api.Transform_get_rotation(leg.thigh));
    const Vec3 at = api.Transform_get_position(leg.shin);
    g_legs[side][1].turnInWorld(leg.shin, turnBetween(api.Transform_get_position(leg.foot) - at, hip + down * reach - at) *
                                              api.Transform_get_rotation(leg.shin));
    g_legs[side][2].turnInWorld(leg.foot, leg.sole.rotation);
}

void placeBody(Object* biped, const xr::Frame& frame, float dt) {
    Object* references = unity::field<Object*>(biped, api.biped_references);
    if (references == nullptr) {
        return;
    }
    Object* pelvis = unity::field<Object*>(references, api.references_pelvis);
    Object* left = unity::field<Object*>(references, api.references_leftUpperArm);
    Object* right = unity::field<Object*>(references, api.references_rightUpperArm);
    if (!isAlive(pelvis) || !isAlive(left) || !isAlive(right)) {
        return;
    }
    const bool own = isAlive(g_character.get()) && api.Behaviour_get_enabled(g_character.get()) &&
                     isAlive(g_anchor.get()) && rotate(api.Transform_get_rotation(g_anchor.get()), {0, 1, 0}).y >
                                                    std::cos(g_config.maxBodyTilt * kDegrees);
    g_bodyWeight = std::clamp(g_bodyWeight + (own ? kBodyFade : -kBodyFade) * dt, 0.0f, 1.0f);
    const Pose head = headInWorld(frame.head);
    const float down = std::max(0.0f, -rotate(head.rotation, {0, 0, 1}).y);
    const Vec3 goal = (head * Pose{kNeck, {}}).position +
                      rotate(yawOnly(head.rotation), {0, -kShouldersBelow, -kShouldersBehind - kBehindLookingDown * down});
    Vec3 offset = goal - (api.Transform_get_position(left) + api.Transform_get_position(right)) * 0.5f;
    offset.y = std::clamp(offset.y, -kDeepestBody, kHighestBody);
    const float distance = std::hypot(offset.x, offset.z);
    if (distance > kFarthestBody) {
        offset.x *= kFarthestBody / distance;
        offset.z *= kFarthestBody / distance;
    }
    offset = offset * g_bodyWeight;
    const Leg legs[2] = {findLeg(0, references), findLeg(1, references)};
    g_pelvis.move(pelvis, offset);
    const Vec3 ahead = rotate(api.Transform_get_rotation(api.GameObject_get_transform(g_player.get())), {0, 0, 1});
    for (int i = 0; i < 2; ++i) {
        if (isAlive(legs[i].thigh) && offset.y != 0) {
            bendLeg(i, legs[i], legs[i].sole.position + Vec3{offset.x, 0, offset.z}, ahead);
        }
    }
}

// The arms of the character are shorter than those of most players. What is missing is taken from the shoulder, which
// is out of sight, so that the hand that is drawn is always where the real one is.
void lengthenArm(int side, Object* references, Object* upperArm, Vec3 hand) {
    Object* foreArm = unity::field<Object*>(references, side == 0 ? api.references_leftForearm : api.references_rightForearm);
    Object* bone = unity::field<Object*>(references, side == 0 ? api.references_leftHand : api.references_rightHand);
    if (!isAlive(foreArm) || !isAlive(bone)) {
        return;
    }
    const Vec3 shoulder = api.Transform_get_position(upperArm), elbow = api.Transform_get_position(foreArm);
    const float arm = length(elbow - shoulder) + length(api.Transform_get_position(bone) - elbow);
    const float missing = length(hand - shoulder) - arm * kArmStretch;
    if (missing > 0) {
        g_shoulders[side].move(upperArm, normalized(hand - shoulder) * std::min(missing, kLongestArm));
    }
}

void driveArms(Object* biped, const xr::Frame& frame, aim::Hand (&hands)[2]) {
    Object* solvers = unity::field<Object*>(biped, api.biped_solvers);
    Object* references = unity::field<Object*>(biped, api.biped_references);
    if (solvers == nullptr || references == nullptr) {
        return;
    }
    const Pose toWorld = headInWorld(frame.head) * inverse(frame.head);
    const int solverOffsets[2] = {api.solvers_leftHand, api.solvers_rightHand};
    const int armOffsets[2] = {api.references_leftUpperArm, api.references_rightUpperArm};
    const int boneOffsets[2] = {api.references_leftHand, api.references_rightHand};
    for (int i = 0; i < 2; ++i) {
        Object* bone = unity::field<Object*>(references, boneOffsets[i]);
        hands[i].bone = isAlive(bone) ? bone : nullptr;
        hands[i].tracked = frame.hands[i].valid;
        hands[i].wrist = wristOf(frame.hands[i], toWorld, i == 0);
        hands[i].controller = (toWorld * frame.hands[i].grip).position;
        hands[i].ray = toWorld * frame.hands[i].aim;
    }
    aim::hold(hands[1], hands[0]);
    two_hands::steady(hands[1], hands[0]);
    carry::steady(hands, headInWorld(frame.head), g_player.get());
    bool attached = false;
    // The right one first: the left one may hold on to what it carries.
    for (int i = 1; i >= 0; --i) {
        Object* solver = unity::field<Object*>(solvers, solverOffsets[i]);
        Object* upperArm = unity::field<Object*>(references, armOffsets[i]);
        if (solver != nullptr && isAlive(upperArm)) {
            if (hands[i].tracked && g_config.armStrength > 0) {
                lengthenArm(i, references, upperArm, hands[i].wrist.position);
            }
            setArm(solver, placeElbow(i, upperArm), hands[i]);
            holdItem(i, solver, references, upperArm, hands[i].tracked && !attached);
            if (i == 1 && hands[1].tracked) {
                const Pose right{unity::field<Vec3>(solver, api.ik_position), unity::field<Quat>(solver, api.ik_rotation)};
                Pose barrel;
                attached = (aim::heldBy(right, barrel) && reload::attach(barrel, hands[0])) ||
                           two_hands::attach(right, hands[0]);
            }
        }
    }
}

// The solver turns the hand and leaves the forearm as it is, which wrings the skin of the wrist. The forearm has bones
// to spread that turn. The skin and the jacket were each modelled with the hand turned another way, 82 degrees apart,
// and the bones differ by 30 and by another 55 percent of that. Palms of players turn up further than in either, and
// then the forearm begins to turn at the elbow.
void turnForeArm(int side, Object* biped, Object* hand) {
    constexpr float kModelled = 66.0f, kMiddle = 0.30f, kEnd = 0.55f, kElbow = 0.25f; // degrees, parts
    constexpr float kNatural = 90.0f, kFarthest = 200.0f; // degrees: between palm up and palm down, and from there
    Object* references = unity::field<Object*>(biped, api.biped_references);
    Object* foreArm = unity::field<Object*>(references, side == 0 ? api.references_leftForearm : api.references_rightForearm);
    Object* end = api.Transform_get_parent(hand);
    Object* middle = isAlive(end) ? api.Transform_get_parent(end) : nullptr;
    Object* start = isAlive(middle) ? api.Transform_get_parent(middle) : nullptr;
    if (!isAlive(start) || !isAlive(foreArm) || api.Transform_get_parent(start) != foreArm) {
        return;
    }
    const Quat held = api.Transform_get_rotation(hand);
    const Vec3 at = api.Transform_get_position(hand);
    float roll = rollOf(conjugate(api.Transform_get_rotation(start)) * held);
    roll = g_rolls[side] + wrapDegrees(roll - g_rolls[side]);
    if (std::abs(roll - kNatural) > kFarthest) {
        roll = kNatural + wrapDegrees(roll - kNatural);
    }
    g_rolls[side] = roll;
    const float atElbow = std::max(roll - kModelled, 0.0f) * kElbow;
    roll -= atElbow;
    g_foreArms[side][0].turn(start, TurnedBone::local(start) * fromYaw(atElbow));
    g_foreArms[side][1].turn(middle, fromYaw((roll - kModelled) * kMiddle));
    g_foreArms[side][2].turn(end, fromYaw((roll - kModelled) * kEnd));
    api.Transform_set_rotation(hand, held);
    g_hands[side].move(hand, at - api.Transform_get_position(hand)); // the bones are not quite in a line
}

// The arms are solved after the animation and before the skin is computed, which is long before the frame
// is rendered. So the body and the hands are placed here, with the poses predicted for this frame.
void hookedLateUpdate(Object* self, const MethodInfo* method) {
    if (g_driving && self == g_biped.get() && nowMs() - g_lastPlace < 500) {
        xr::Frame frame;
        if (simulator::active() || simulator::overHeadset() ? simulator::predict(frame) : xr::predict(frame)) {
            const float dt = static_cast<float>(std::min(nowMs() - g_lastPlace, 100.0) * 0.001);
            alignBody(frame, dt);
            g_bodyDone = true;
            updateOrigin();
            putBonesBack();
            placeBody(self, frame, dt);
            aim::Hand hands[2];
            driveArms(self, frame, hands);
            g_originalLateUpdate(self, method);
            for (int i = 0; i < 2; ++i) {
                if (hands[i].tracked && hands[i].bone != nullptr && g_config.armStrength > 0) {
                    turnForeArm(i, self, hands[i].bone);
                }
            }
            carry::placed();
            throwing::look(headInWorld(frame.head));
            aim::placed(hands[1]);
            reload::placed(hands[0]);
            grasp::close(1, hands[1].bone, nullptr, hands[1].tracked);
            reach::placed(hands);
            building::placed(hands);
            return;
        }
    }
    if (self == g_biped.get()) {
        putBonesBack();
        g_bodyWeight = 0;
    }
    g_originalLateUpdate(self, method);
}

// Looking down, the game bends the character over and takes its camera down and forward with it. The neck of the player
// has already done that, and the body goes where the head is. So the animation is told that the look is level.
void (*g_originalLookAngle)(Object*, float, const MethodInfo*) = nullptr;
constexpr float kUnknown = 1000.0f;
float g_lookedDown = kUnknown; // degrees
void hookedLookAngle(Object* self, float last, const MethodInfo* method) {
    Object* camera = g_view == View::FirstPerson && g_driving && nowMs() - g_lastPlace < 500
                         ? api.LocalPlayer_get_MainCam()
                         : nullptr;
    if (!isAlive(camera) || unity::field<bool>(self, api.animatorControl_isNetworkPlayer) ||
        api.PlayerAnimatorControl_get_IsSwimming(self)) {
        g_lookedDown = kUnknown;
        g_originalLookAngle(self, last, method);
        return;
    }
    Object* transform = transformOf(camera);
    const Quat rotation = api.Transform_get_rotation(transform);
    g_lookedDown = -std::asin(std::clamp(rotate(rotation, {0, 0, 1}).y, -1.0f, 1.0f)) / kDegrees;
    api.Transform_set_rotation(transform, yawOnly(rotation));
    g_originalLookAngle(self, last, method);
    api.Transform_set_rotation(transform, rotation);
}

// Nodding is an answer to the companions, and is told from the same angle.
void (*g_originalNodding)(Object*, float, const MethodInfo*) = nullptr;
void hookedNodding(Object* self, float angle, const MethodInfo* method) {
    constexpr float kFull = 82.0f, kUp = -1.0f, kDown = 0.75f, kLevel = 0.1f; // as the game works it out
    if (g_lookedDown != kUnknown && !unity::field<bool>(self, api.animatorControl_isNetworkPlayer)) {
        angle = std::clamp(g_lookedDown / kFull, kUp, kDown) - kLevel;
    }
    g_originalNodding(self, angle, method);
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
        for (MovedBone* bone : {&g_hands[0], &g_hands[1], &g_shoulders[0], &g_shoulders[1], &g_pelvis}) {
            bone->bone.set(nullptr);
        }
        for (auto* bones : {&g_foreArms, &g_legs}) {
            for (auto& side : *bones) {
                for (TurnedBone& bone : side) {
                    bone.bone.set(nullptr);
                }
            }
        }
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
    crouch(frame, now);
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
        const Pose left = wristOf(frame.hands[0], head * inverse(frame.head), true);
        inventory::reach(camera, frame.hands[0].valid ? &left : nullptr);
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
                &g_originalLateUpdate) &&
           hook("PlayerAnimatorControl.UpdateCameraAngleParams",
                api.PlayerAnimatorControl_UpdateCameraAngleParams.address(), &hookedLookAngle, &g_originalLookAngle) &&
           hook("PlayerAnimatorControl.TrackNodding", api.PlayerAnimatorControl_TrackNodding.address(), &hookedNodding,
                &g_originalNodding);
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

void centreHead() {
    g_haveNeutral = false;
}

Pose place(xr::Frame& frame, Object* camera, const Situation& now) {
    if (g_config.seated != g_lastSeated) {
        g_lastSeated = g_config.seated;
        g_haveNeutral = false;
    }
    if (!g_haveNeutral) {
        g_haveNeutral = true;
        g_neutral = frame.head.position;
        LOG_INFO("View centred, head at %.2f m, floor at %.2f m", g_neutral.y, frame.floor);
    }
    measureHead(frame);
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
    frame.darkness = darkness(frame, now);
    g_bodyDone = false;
    g_lastPlace = nowMs();
    return head;
}

bool crouching() {
    return g_crouched;
}

void letGo() {
    g_driving = false;
    putBonesBack();
    inventory::close();
    inventory::castFromMouse();
    showBody();
    switchArms(false);
    switchMouseLook(true);
}

} // namespace sonsvr::player
