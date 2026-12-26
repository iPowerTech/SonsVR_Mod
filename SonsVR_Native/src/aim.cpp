#include "aim.h"

#include "clock.h"
#include "haptics.h"
#include "hook.h"
#include "log.h"
#include "reload.h"
#include "throwing.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace sonsvr::aim {

namespace {

using il2cpp::MethodInfo;
using il2cpp::Object;
using il2cpp::Ref;
using unity::api;
using unity::isAlive;

constexpr double kFreshMs = 250;
constexpr float kDegrees = 0.0174532925f;
constexpr Vec3 kPalm{0, -0.09f, 0.03f}; // what the right hand holds, seen from its bone
constexpr float kLongestGun = 1.5f;
constexpr float kLineAtHand = 0.012f, kLineAtTarget = 0.12f; // metres, how wide the path of a throw is drawn
constexpr double kSettleMs = 400;       // a grip that lasts this long is not part of a movement
constexpr double kNextArrowMs = 2500;    // the next arrow is on the string by then
constexpr float kSameGrip = 0.01f, kSameTurn = 3.0f * kDegrees;

// The weapon in the hand of the player that shoots or is thrown
Ref g_controller;
double g_controllerSeen = -1e9;
bool g_thrown = false;

// The game hangs guns for two hands from the chest and lays the hands on them. They come along with the right one.
Ref g_mount;
Pose g_barrelInMount;
Pose g_arrowOnBow, g_arrowSeen; // seen from the bow
bool g_arrowKnown = false;
double g_arrowSince = 0;
Pose g_barrelInHand; // seen from the bone of the right hand

// The animations for loading and for the recoil move the gun in the hand. Only a grip that lasts counts, and the one
// on a loaded gun over the one on an empty gun, where the hand is about to load it.
enum class Grip { None, Empty, Loaded };
Grip g_known = Grip::None;
Pose g_grip;
double g_gripSince = 0;

Pose g_barrel, g_ray; // in the world, as last seen
Vec3 g_palm, g_handAt;
double g_barrelSeen = -1e9, g_raySeen = -1e9;
double g_lastShot = -1e9, g_pulled = 0; // when, 0 when the pull has been dealt with

Pose poseOf(Object* transform) {
    return {api.Transform_get_position(transform), api.Transform_get_rotation(transform)};
}

void place(Object* transform, const Pose& pose) {
    api.Transform_set_position(transform, pose.position);
    api.Transform_set_rotation(transform, pose.rotation);
}

bool ofPlayer(Object* weapon) {
    if (unity::field<bool>(weapon, api.ranged_isLocalPlayer)) {
        return true;
    }
    Object* player = api.LocalPlayer_get_GameObject(); // spears are not marked
    return isAlive(player) &&
           api.Transform_IsChildOf(api.Component_get_transform(weapon), api.GameObject_get_transform(player));
}

constexpr double kAnswerMs = 40, kPullLastsMs = 200;

bool fresh(double seen) {
    return nowMs() - seen < kFreshMs;
}

void logOnce(Object* weapon, const char* what, const Pose& from) {
    static const Object* last = nullptr;
    if (weapon != last) {
        last = weapon;
        const float across = dot(rotate(from.rotation, {0, 0, 1}), rotate(g_ray.rotation, {0, 0, 1}));
        LOG_INFO("%s: %s, %.0f degrees from where the controller points", what,
                 il2cpp::toUtf8(api.Object_get_name(weapon)).c_str(), std::acos(std::min(across, 1.0f)) / kDegrees);
    }
}

using UpdateFunction = void(Object*, const MethodInfo*);
UpdateFunction* g_originalUpdate = nullptr;

// Runs in every frame for the weapon the player has in the hand. While one is put away for another both run.
void hookedUpdate(Object* self, const MethodInfo* method) {
    if (g_controller.get() != self && !fresh(g_controllerSeen)) {
        g_controller.set(self);
        g_mount.set(nullptr);
        g_barrelSeen = -1e9;
        g_gripSince = nowMs();
        g_known = Grip::None;
        g_arrowKnown = false;
        const std::string kind = il2cpp::className(self);
        const auto has = [&](const char* word) { return kind.find(word) != std::string::npos; };
        g_thrown = has("Grenade") || has("Molotov") || has("Rock") || has("Bomb") || has("Flare");
        LOG_INFO("Ranged weapon: %s%s", kind.c_str(), g_thrown ? ", thrown" : "");
    }
    if (g_controller.get() == self) {
        g_controllerSeen = nowMs();
    }
    // Some weapons only shoot while the game aims them, which it takes its time to begin. Here the barrel follows the
    // hand all the time, so the trigger is enough.
    const bool free = g_controller.get() == self && !g_thrown && fresh(g_barrelSeen);
    bool& mustAim = unity::field<bool>(self, api.rangedController_mustAim);
    const bool before = mustAim;
    mustAim = before && !free;
    g_originalUpdate(self, method);
    mustAim = before;
    // The game does not shoot before its own animation of the pump, the bolt or of drawing the weapon is over. When the
    // hand has done all that already, a pull it does not answer is answered here.
    if (free && g_pulled && nowMs() - g_pulled > kAnswerMs) {
        const bool late = nowMs() - g_pulled > kPullLastsMs;
        float& sinceShot = unity::field<float>(self, api.rangedController_sinceShot);
        if (!late && g_lastShot < g_pulled && reload::armed() &&
            sinceShot > unity::field<float>(self, api.rangedController_fireDelay) &&
            !unity::field<bool>(self, api.rangedController_unequipping)) {
            sinceShot = 0;
            api.RangedWeaponController_TriggerFireWeapon(self);
        }
        g_pulled = 0;
    }
}

using ShootFunction = void(Object*, Quat, const MethodInfo*);
ShootFunction* g_originalShoot = nullptr;

// Every shot of the player ends up here, with the direction already chosen. The game may shoot while the arms are
// where the animation put them, so what counts is where the barrel was last seen.
// What a shot does to the hands that hold the gun.
void recoil() {
    struct Kick {
        const char* controller;
        float strength, ms;
    };
    constexpr Kick kKicks[] = {{"Shotgun", 1.0f, 140}, {"Rifle", 1.0f, 120}, {"Revolver", 0.9f, 90}, {"CompactPistol", 0.8f, 70},
                               {"Crossbow", 0.5f, 50}, {"StunGun", 0.4f, 60}};
    Kick kick{"", 0.4f, 40}; // bows and slingshots
    const std::string name = isAlive(g_controller.get()) ? il2cpp::className(g_controller.get()) : "";
    for (const Kick& known : kKicks) {
        if (name.find(known.controller) != std::string::npos) {
            kick = known;
            break;
        }
    }
    haptics::pulse(1, kick.strength, kick.ms);
    if (reload::supports()) {
        haptics::pulse(0, kick.strength * 0.7f, kick.ms);
    }
}

void hookedShoot(Object* self, Quat rotation, const MethodInfo* method) {
    Object* origin = unity::field<Object*>(self, api.weapon_physicalSpawnPoint);
    if (ofPlayer(self) && fresh(g_barrelSeen) && isAlive(origin)) {
        place(origin, g_barrel);
        rotation = g_barrel.rotation;
        logOnce(self, "Shot", g_barrel);
        g_lastShot = nowMs();
        reload::shot();
        recoil();
    }
    g_originalShoot(self, rotation, method);
}

// Thrown things fly in an arc, so the game throws them a little upwards.
Vec3 throwDirection(Object* weapon) {
    Object* offsets = unity::field<Object*>(weapon, api.ranged_trajectoryOffsetData);
    const float up = isAlive(offsets) ? unity::field<float>(offsets, api.trajectoryOffset_arcAngle) * kDegrees : 0.0f;
    return rotate(throwing::from().rotation, {0, std::sin(up), std::cos(up)});
}

using ThrowFunction = void(Object*, Vec3, Object*, Vec3, const MethodInfo*);
ThrowFunction* g_originalThrow = nullptr;

void hookedThrow(Object* self, Vec3 direction, Object* visual, Vec3 position, const MethodInfo* method) {
    if (ofPlayer(self) && fresh(g_raySeen)) {
        direction = throwDirection(self);
        position = throwing::from().position;
        logOnce(self, "Throw", {position, lookAlong(direction)});
        haptics::pulse(1, 0.4f, 50);
    }
    g_originalThrow(self, direction, visual, position, method);
}

// The line and the mark that show where it is going to land. The result is a structure that is returned in memory
// of the caller.
using SimulateFunction = void*(void*, Object*, Vec3, Vec3, const MethodInfo*);
SimulateFunction* g_originalSimulate = nullptr;

void* hookedSimulate(void* result, Object* self, Vec3 position, Vec3 direction, const MethodInfo* method) {
    if (ofPlayer(self)) {
        if (fresh(g_barrelSeen)) {
            position = g_barrel.position;
            direction = rotate(g_barrel.rotation, {0, 0, 1});
        } else if (fresh(g_raySeen)) {
            position = throwing::from().position;
            direction = throwDirection(self);
        }
        if (Object* line = unity::field<Object*>(self, api.ranged_trajectoryPath); g_thrown && isAlive(line)) {
            api.LineRenderer_set_startWidth(line, kLineAtTarget); // the game draws it from there
            api.LineRenderer_set_endWidth(line, kLineAtHand);
        }
    }
    return g_originalSimulate(result, self, position, direction, method);
}

// The point shots leave from, on the weapon in the hand.
Object* heldMuzzle() {
    if (g_thrown || !fresh(g_controllerSeen) || !isAlive(g_controller.get())) {
        return nullptr;
    }
    Object* weapon = api.RangedWeaponController_GetRangedWeapon(g_controller.get());
    Object* muzzle = isAlive(weapon) ? api.RangedWeapon_GetProjectileTransform(weapon) : nullptr;
    return isAlive(muzzle) ? muzzle : nullptr;
}

bool loaded() {
    Object* weapon = api.RangedWeaponController_GetRangedWeapon(g_controller.get());
    Object* ammo = isAlive(weapon) ? unity::field<Object*>(weapon, api.ranged_ammo) : nullptr;
    return ammo != nullptr && unity::field<int>(ammo, api.ammo_count) > 0;
}

// Where the barrel is. The game turns that point away from the barrel, towards what is in the view. For guns it keeps
// where the point belongs. Bows and slingshots have none, they lie along the arrow.
Pose barrelOf(Object* muzzle) {
    Object* constraint = unity::field<Object*>(g_controller.get(), api.rangedController_constraint);
    if (isAlive(constraint) && api.Component_get_transform(constraint) == muzzle &&
        unity::field<bool>(constraint, api.constraint_hasDefaults)) {
        Object* gun = api.Transform_get_parent(muzzle);
        return {api.Transform_TransformPoint(gun, unity::field<Vec3>(constraint, api.constraint_position)),
                api.Transform_get_rotation(gun) * unity::field<Quat>(constraint, api.constraint_rotation)};
    }
    // Bows aim along the arrow. It is shot, and the next one comes from the quiver, while the bow stays in the hand: so
    // only its place on the bow is taken from it.
    Object* weapon = api.RangedWeaponController_GetRangedWeapon(g_controller.get());
    Object* bow = api.Component_get_transform(weapon);
    if (g_arrowKnown && (reload::drawing() || reload::arrowAway() || nowMs() - g_lastShot < kNextArrowMs)) {
        g_arrowSince = nowMs(); // what was seen before does not count as having lasted
        return poseOf(bow) * g_arrowOnBow;
    }
    Object* arrow = api.RangedWeapon_GetProjectileVisualTransform(weapon);
    const Pose seen = inverse(poseOf(bow)) * poseOf(isAlive(arrow) ? arrow : muzzle);
    if (length(seen.position - g_arrowSeen.position) > kSameGrip || angleBetween(seen.rotation, g_arrowSeen.rotation) > kSameTurn) {
        g_arrowSeen = seen;
        g_arrowSince = nowMs();
    }
    if (!g_arrowKnown || (loaded() && nowMs() - g_arrowSince > kSettleMs)) {
        g_arrowOnBow = seen;
        g_arrowKnown = loaded() && nowMs() - g_arrowSince > kSettleMs;
    }
    return poseOf(bow) * g_arrowOnBow;
}

void learnGrip(const Pose& barrelInHand) {
    if (g_known != Grip::None && reload::drawing()) {
        return; // it would be the arrow that is pulled back
    }
    if (g_arrowKnown && g_known != Grip::None && nowMs() - g_lastShot < kNextArrowMs) {
        return; // the animation that fetches the next arrow
    }
    if (g_known != Grip::None && length(barrelInHand.position) > kLongestGun) {
        return; // an arrow that has been shot
    }
    if (length(barrelInHand.position - g_grip.position) > kSameGrip ||
        angleBetween(barrelInHand.rotation, g_grip.rotation) > kSameTurn) {
        g_grip = barrelInHand;
        g_gripSince = nowMs();
    }
    const bool lasts = nowMs() - g_gripSince > kSettleMs;
    const Grip kind = !lasts ? Grip::None : loaded() ? Grip::Loaded : Grip::Empty;
    if (kind >= g_known) {
        g_known = kind;
        g_barrelInHand = barrelInHand;
    }
}

// The game moves a gun about in the hand while it works the bolt or the pump itself. It is held still, and given back
// before the next frame is measured, should the game not write it every time.
Ref g_steadied;
Pose g_steadiedRest, g_steadiedTo; // in its parent

Pose localPose(Object* transform) {
    return inverse(poseOf(api.Transform_get_parent(transform))) * poseOf(transform);
}

void releaseGun() {
    Object* gun = g_steadied.get();
    if (isAlive(gun) && isAlive(api.Transform_get_parent(gun))) {
        const Pose now = localPose(gun);
        if (length(now.position - g_steadiedTo.position) < 1e-3f && angleBetween(now.rotation, g_steadiedTo.rotation) < 1e-2f) {
            place(gun, poseOf(api.Transform_get_parent(gun)) * g_steadiedRest);
        }
    }
    g_steadied.set(nullptr);
}

void steadyGun(Object* muzzle) {
    Object* weapon = api.RangedWeaponController_GetRangedWeapon(g_controller.get());
    if (g_thrown || g_known == Grip::None || (reload::drawing() && !g_arrowKnown) || !isAlive(weapon)) {
        return;
    }
    Object* gun = api.Component_get_transform(weapon);
    if (!isAlive(gun) || !isAlive(api.Transform_get_parent(gun)) || !api.Transform_IsChildOf(muzzle, gun)) {
        return;
    }
    const Pose shift = g_barrel * inverse(barrelOf(muzzle));
    if (length((shift * barrelOf(muzzle)).position - barrelOf(muzzle).position) > kLongestGun) {
        return; // an arrow that has been shot
    }
    g_steadied.set(gun);
    g_steadiedRest = localPose(gun);
    place(gun, shift * poseOf(gun));
    g_steadiedTo = localPose(gun);
}

Object* mountOf(Object* muzzle) {
    if (!isAlive(g_mount.get())) {
        Object* at = muzzle;
        while (isAlive(at) && il2cpp::toUtf8(api.Object_get_name(at)) != "WeaponRoot") {
            at = api.Transform_get_parent(at);
        }
        if (!isAlive(at) || !isAlive(api.Transform_get_parent(at))) {
            return nullptr;
        }
        g_mount.set(at);
    }
    return g_mount.get();
}

} // namespace

bool install() {
    return hook("RangedWeaponController.UpdateLocalPlayer", api.RangedWeaponController_UpdateLocalPlayer.address(),
                &hookedUpdate, &g_originalUpdate) &&
           hook("RangedWeapon.ShootInternal", api.RangedWeapon_ShootInternal.address(), &hookedShoot,
                &g_originalShoot) &&
           hook("RangedWeapon.Throw", api.RangedWeapon_Throw.address(), &hookedThrow, &g_originalThrow) &&
           hook("RangedWeapon.SimulateTrajectory", api.RangedWeapon_SimulateTrajectory.address(), &hookedSimulate,
                &g_originalSimulate);
}

void hold(Hand& hand, const Hand& left) {
    Object* muzzle = heldMuzzle();
    if (muzzle == nullptr || !hand.tracked || hand.bone == nullptr) {
        return;
    }
    releaseGun();
    const Pose bone = poseOf(hand.bone);
    if (api.Transform_IsChildOf(muzzle, hand.bone)) {
        learnGrip(inverse(bone) * barrelOf(muzzle));
    } else if (Object* mount = mountOf(muzzle)) {
        if (!reload::drawing() || g_arrowKnown) {
            g_barrelInMount = inverse(poseOf(mount)) * barrelOf(muzzle);
        }
        learnGrip(inverse(bone) * barrelOf(muzzle));
    } else {
        return;
    }
    const Quat barrel = reload::steadied(hand.ray.rotation, left.tracked ? left.controller - hand.controller : Vec3{});
    hand.wrist.rotation = barrel * conjugate(g_barrelInHand.rotation);
    hand.wrist.position = hand.controller - rotate(hand.wrist.rotation, kPalm);
}

bool heldBy(const Pose& hand, Pose& barrel) {
    if (heldMuzzle() == nullptr || g_known == Grip::None) {
        return false;
    }
    barrel = hand * g_barrelInHand;
    return true;
}

void placed(const Hand& hand) {
    if (!hand.tracked || hand.bone == nullptr) {
        return;
    }
    g_ray = hand.ray;
    g_handAt = hand.controller;
    g_raySeen = nowMs();
    Object* muzzle = heldMuzzle();
    if (muzzle == nullptr) {
        return;
    }
    g_barrel = poseOf(hand.bone) * g_barrelInHand;
    g_palm = poseOf(hand.bone).position + rotate(poseOf(hand.bone).rotation, kPalm);
    if (!api.Transform_IsChildOf(muzzle, hand.bone)) {
        Object* mount = g_mount.get();
        if (!isAlive(mount)) {
            return;
        }
        place(mount, g_barrel * inverse(g_barrelInMount));
    } else {
        steadyGun(muzzle);
    }
    g_barrelSeen = nowMs();
}

Object* thrownItem() {
    return g_thrown && fresh(g_controllerSeen) && fresh(g_raySeen) && isAlive(g_controller.get()) ? g_controller.get()
                                                                                                 : nullptr;
}

void trigger(bool pulled) {
    static bool before = false;
    if (pulled && !before) {
        g_pulled = nowMs();
    }
    before = pulled;
}

bool held(Gun& gun) {
    if (heldMuzzle() == nullptr || !fresh(g_barrelSeen)) {
        return false;
    }
    gun = {g_controller.get(), api.RangedWeaponController_GetRangedWeapon(g_controller.get()), g_barrel, g_palm,
           g_handAt};
    return true;
}

} // namespace sonsvr::aim
