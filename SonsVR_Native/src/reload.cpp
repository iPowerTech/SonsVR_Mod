#include "reload.h"

#include "bends.h"
#include "clock.h"
#include "config.h"
#include "grasp.h"
#include "haptics.h"
#include "hook.h"
#include "log.h"
#include "two_hands.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <utility>

namespace sonsvr::reload {

namespace {

using il2cpp::MethodInfo;
using il2cpp::Object;
using il2cpp::Ref;
using unity::api;
using unity::isAlive;

constexpr Vec3 kLeftPalm{0.03f, 0.095f, 0.005f}; // seen from the bone of the left hand
constexpr float kInsertReach = 0.10f; // metres between the ammunition and its place in the gun
constexpr float kReach = 0.12f;       // between the palm and what it takes hold of
constexpr float kLetGo = 0.35f;       // the hand has been pulled off
constexpr float kMoveBack = 0.8f, kMoveHome = 0.25f; // parts of the way
constexpr float kLocked = 0.03f;      // metres a loaded pump or bolt has to be pulled before it moves
constexpr double kFallMs = 700;
constexpr double kThrownMs = 900;
constexpr Vec3 kThrown{1.5f, 1.4f, -0.2f}; // metres per second, to the right of the gun
constexpr float kThrownSpin = 900.0f;      // degrees per second
constexpr float kCylinderOpen = 80.0f; // degrees
constexpr float kFlickSpeed = 10.0f;   // radians per second about the barrel
constexpr double kFlickAfterMs = 400;
constexpr float kBoltLift = 60.0f, kBoltLiftWay = 0.015f; // degrees, metres of the way in which it is lifted
constexpr float kWinding = 720.0f;     // degrees of the crank that draw the crossbow
constexpr float kCrankInner = 0.03f;   // metres from the axis within which the hand has no direction
constexpr float kDrawnEnough = 0.5f;   // part of the way at which letting go of the string shoots
constexpr float kWithString = 0.9f, kArrowTurn = 10.0f; // parts that move with the string: share of its way, degrees
constexpr double kAfterShotMs = 250;   // the weapon stays where both hands had it while the game shoots
constexpr double kReturnMs = 150;

// Between the tips of thumb and first finger, for what is small. Magazines lie across the bent fingers.
constexpr grasp::Grip kPinch{{0.058f, 0.098f, -0.026f}, {0, 15, 10}, {20, 48, 28}, {30, 50, 32}};
constexpr grasp::Grip kAround{{0.042f, 0.118f, -0.004f}, {5, 5, 5}, {22, 38, 25}, {25, 40, 25}};

// What the left hand may take from the belt, seen from the neck: downwards and around, in metres. Wide, because a
// player who looks down for it bends forward and leaves the hips behind.
constexpr Vec3 kNeck{0, -0.10f, -0.08f}; // seen from the eyes
constexpr float kClearOfGun = 0.20f; // metres, a hand nearer than this was meant for the gun
constexpr float kBeltTop = -0.25f, kBeltBottom = -1.10f, kBeltAround = 0.55f;

// Everything below is seen from the root of the model, in metres.
struct Design {
    const char* controller; // part of the name of the class
    const char* model;      // part of the name of the weapon, null for any
    Vec3 ahead;             // along the barrel

    // Where the bone of the left hand is when it supports the weapon, taken from the animations of the game.
    Placed support;
    bool steers; // a long gun, it points along both hands

    // The first ammunition part is put in the hand, the second one goes along with it.
    const char* ammo[2];
    const grasp::Grip* grip;
    Vec3 ammoHeld; // what is between the fingers, seen from that part
    const char* port; // where the ammunition goes in, null: where the first part belongs
    bool drops;       // has a magazine
    bool single;      // one round at a time
    const char* cylinder; // swings out, null: something is dropped or nothing opens

    // What is worked at the end, and what goes along with it.
    const char* rack[2];
    Vec3 rackAt[2];
    Vec3 rackGrip; // the hand takes it here. Not used where it is the support that moves
    float rackTravel;
    bool rackIsSupport;
    bool rackSprings; // it returns when let go
    bool rackEach;    // has to be worked after every shot
    bool rackTurns;   // a bolt, it is lifted first
    // Where the round that is fired lies, when the model shows it: the first ammunition part. The animation of the game
    // throws it out by itself after the shot, here it stays until the hand works the action.
    bool showsSpent;
    Vec3 spentAt;
    const char* sounds[2]; // of its way back and home, which that animation plays by itself as well

    std::span<const Bend> bends;
    const char* crank;
    // A string that is drawn: where it is held, slack and drawn, and the bone of the hand seen from there.
    Vec3 nock[2];
    Placed nockHand;
};

constexpr Vec3 kX{1, 0, 0}, kY{0, 1, 0}, kZ{0, 0, 1};
constexpr Vec3 kCrankAxis{0.034f, 0.078f, -0.103f}; // it turns about x
constexpr float kCrankRadius = 0.104f, kCrankKnob = 0.03f;

const Design kDesigns[] = {
    {.controller = "CompactPistol",
     .ahead = kX,
     .support = {{-0.068f, -0.032f, 0.045f}, {-0.23f, -0.84f, -0.50f}, {0.97f, -0.21f, -0.11f}},
     .ammo = {"clip_group1", "clip_group3"},
     .grip = &kAround,
     .ammoHeld = {-0.01f, -0.02f, 0},
     .drops = true,
     .rack = {"Slide"},
     .rackAt = {{0.047f, 0.065f, 0}},
     .rackGrip = {0.010f, 0.075f, 0},
     .rackTravel = 0.045f,
     .rackSprings = true},
    {.controller = "StunGun",
     .ahead = kX,
     .support = {{-0.050f, -0.014f, 0.060f}, {-0.29f, -0.83f, -0.47f}, {0.92f, -0.11f, -0.38f}},
     .ammo = {"char_StunGunClip"},
     .grip = &kAround,
     .drops = true},
    {.controller = "Revolver",
     .ahead = kX,
     .support = {{-0.055f, 0.044f, 0.038f}, {-0.27f, -0.49f, 0.83f}, {0.96f, -0.13f, 0.24f}},
     .ammo = {"RevolverBullet1"},
     .grip = &kPinch,
     .cylinder = "CylinderPivot"},
    {.controller = "Rifle",
     .ahead = kZ,
     .support = {{-0.060f, 0.011f, 0.142f}, {0.59f, 0.01f, -0.81f}, {0.81f, 0.08f, 0.59f}},
     .steers = true,
     .ammo = {"RifleShell", "RifleBullet"},
     .grip = &kPinch,
     .single = true,
     .rack = {"RifleBolt"},
     .rackAt = {{0, 0.076f, 0}},
     .rackGrip = {0.045f, 0.056f, 0.03f},
     .rackTravel = 0.08f,
     .rackEach = true,
     .rackTurns = true},
    {.controller = "Shotgun",
     .ahead = kZ,
     .support = {{-0.044f, -0.068f, 0.189f}, {0.63f, 0.01f, -0.78f}, {0.78f, -0.02f, 0.63f}},
     .steers = true,
     .ammo = {"Shell01"},
     .grip = &kPinch,
     .port = "ShotgunChamberMesh",
     .single = true,
     .rack = {"ShotgunMagpulMesh", "ShotgunHammerMesh"},
     .rackAt = {{0, 0, 0}, {0.002f, 0.022f, -0.033f}},
     .rackTravel = 0.11f,
     .rackIsSupport = true,
     .rackEach = true,
     .showsSpent = true,
     .spentAt = {0.003f, 0.022f, -0.081f},
     .sounds = {"event:/SotF Events/player sounds/Weapons/shotgun_reload_front",
                "event:/SotF Events/player sounds/Weapons/shotgun_reload_reverse"}},
    {.controller = "Crossbow",
     .ahead = kZ,
     .support = {{-0.069f, 0, 0.203f}, {0.43f, -0.33f, -0.84f}, {0.87f, -0.09f, 0.48f}},
     .steers = true,
     .ammo = {"CrossbowAmmoBolt"},
     .grip = &kPinch,
     .single = true,
     .bends = kCrossbow,
     .crank = "crank_JNT"},
    {.controller = "RopeGun",
     .ahead = kX,
     .support = {{0.066f, 0.063f, 0.064f}, {-0.90f, -0.37f, -0.25f}, {0.43f, -0.84f, -0.31f}}},
    {.controller = "BowWeapon",
     .model = "Tactical",
     .ahead = {0, -1, 0},
     .steers = true,
     .ammo = {"Arrow"},
     .grip = &kPinch,
     .ammoHeld = {0, 0, -0.28f},
     .bends = kTacticalBow,
     .nock = {{-0.003f, 0.285f, 0.052f}, {0.052f, 0.609f, 0.101f}},
     .nockHand = {{-0.065f, 0.088f, -0.010f}, {0.03f, 0.10f, -0.99f}, {0.34f, -0.94f, -0.08f}}},
    {.controller = "BowWeapon",
     .ahead = kZ,
     .steers = true,
     .ammo = {"Arrow"},
     .grip = &kPinch,
     .ammoHeld = {0, 0, -0.28f},
     .bends = kCraftedBow,
     .nock = {{0, 0, -0.249f}, {-0.034f, 0.039f, -0.569f}},
     .nockHand = {{-0.081f, -0.003f, -0.077f}, {0, -0.99f, -0.16f}, {0.49f, -0.14f, 0.86f}}},
    {.controller = "Slingshot",
     .ahead = kX,
     .steers = true,
     .ammo = {"Ammo"},
     .grip = &kPinch,
     .bends = kSlingshot,
     .nock = {{-0.136f, 0.020f, -0.140f}, {-0.503f, -0.001f, -0.145f}},
     .nockHand = {{-0.075f, 0.017f, 0.047f}, {0.03f, 0.60f, 0.80f}, {0.88f, 0.37f, -0.30f}}},
};

Pose poseFrom(const Placed& at) { return {at.position, lookRotation(at.forward, at.up)}; }

Pose poseOf(Object* transform) {
    return {api.Transform_get_position(transform), api.Transform_get_rotation(transform)};
}

void place(Object* transform, const Pose& at) {
    api.Transform_set_position(transform, at.position);
    api.Transform_set_rotation(transform, at.rotation);
}

// A part of the model of the gun. Its place is remembered when the hand starts moving it, and given back after.
struct Part {
    Ref transform;
    Pose rest; // seen from its parent
    Vec3 scale{1, 1, 1};
    bool moved = false, hidden = false, wasOff = false;

    bool alive() const { return isAlive(transform.get()); }
    Object* object() const { return api.Component_get_gameObject(transform.get()); }

    void take() {
        if (alive() && !moved) {
            moved = true;
            rest = inverse(parent()) * pose();
            scale = api.Transform_get_localScale(transform.get());
            wasOff = !api.GameObject_get_activeSelf(object());
            if (wasOff) {
                api.GameObject_SetActive(object(), true);
            }
        }
    }
    void giveBack() {
        if (alive() && moved) {
            show(true);
            place(home());
            if (wasOff) {
                api.GameObject_SetActive(object(), false);
            }
        }
        moved = false;
    }
    void show(bool on) {
        if (alive() && hidden == on) {
            hidden = !on;
            api.Transform_set_localScale(transform.get(), on ? scale : Vec3{0, 0, 0});
        }
    }
    void place(const Pose& at) {
        if (alive()) {
            reload::place(transform.get(), at);
        }
    }
    Pose pose() const { return poseOf(transform.get()); }
    Pose parent() const { return poseOf(api.Transform_get_parent(transform.get())); }
    Pose home() const { return moved ? parent() * rest : pose(); }
};

enum class Holds { Nothing, Ammo, Support, Rack, Crank, String };
constexpr const char* kHoldNames[] = {"nothing", "ammunition", "front of the gun", "moving part", "crank", "string"};

const Design* g_design = nullptr; // null without a weapon that is worked by hand
Ref g_controller, g_weapon;
Part g_ammo[2], g_cylinder, g_port;
Ref g_rack[2], g_crank;
constexpr size_t kMaxBends = 24;
Ref g_bends[kMaxBends];
Pose g_follower; // the second ammunition part seen from the first

bool g_open = false;     // the magazine is out, or the cylinder is
bool g_spent = false;    // an empty case is in the gun
double g_thrownOut = -1e9; // when it left, and from where
Pose g_thrownFrom;
bool g_unworked = false; // the slide, bolt, pump or crank has to be worked before the next shot
double g_opened = 0;
bool g_falling = false;
double g_fallSince = 0;
Pose g_fallFrom;

Holds g_holds = Holds::Nothing;
bool g_atPump = false; // it holds the support, and that is the pump
Vec3 g_grabbed;        // the way from the right hand to the left one when it closed, seen along the barrel
float g_rackAt = 0, g_rackFrom = 0; // metres back from its place
bool g_rackWasBack = false;
float g_draw = 0;      // of the string, 0 to 1
Ref g_nockedBow;       // the one that has an arrow on its string, or a stone in its pouch
float g_wound = 0;     // of the crossbow, 0 to 1
float g_crankTurn = 0, g_crankOffset = 0; // degrees, and between the crank and the hand

Quat g_swing;          // from where the right controller points to where both hands do
double g_swingEnds = -1e9;

aim::Gun g_gun;     // as last placed
Pose g_root;        // of the model, in the world
Pose g_rootInBarrel;
Vec3 g_palm, g_leftAt; // of the left hand: as drawn, and where it really is
Pose g_leftBone;
bool g_handSeen = false;

Object* findPart(Object* root, const char* name) {
    if (name == nullptr) {
        return nullptr;
    }
    auto* all = api.GameObject_GetComponentsInChildren(api.Component_get_gameObject(root), api.Transform, true);
    for (int i = 0; all != nullptr && i < il2cpp::arrayLength(all); ++i) {
        Object* transform = il2cpp::arrayItem(all, i);
        if (isAlive(transform) && il2cpp::toUtf8(api.Object_get_name(transform)) == name) {
            return transform;
        }
    }
    LOG_ERROR("The weapon has no part '%s'", name);
    return nullptr;
}

const Design* designOf(Object* controller) {
    if (!g_config.manualReload || !g_config.arms || !isAlive(controller)) {
        return nullptr;
    }
    const std::string kind = il2cpp::className(controller);
    for (const Design& design : kDesigns) {
        if (kind.find(design.controller) == std::string::npos) {
            continue;
        }
        if (design.model != nullptr) {
            Object* weapon = api.RangedWeaponController_GetRangedWeapon(controller);
            if (!isAlive(weapon) || il2cpp::toUtf8(api.Object_get_name(weapon)).find(design.model) == std::string::npos) {
                continue;
            }
        }
        return &design;
    }
    return nullptr;
}

bool isBow(const Design& design) { return design.nockHand.forward.x != 0 || design.nockHand.forward.y != 0; }

void forget() {
    for (Part* part : {&g_ammo[0], &g_ammo[1], &g_cylinder}) {
        part->giveBack();
        part->transform.set(nullptr);
    }
    g_port.transform.set(nullptr);
    for (Ref* ref : {&g_rack[0], &g_rack[1], &g_crank, &g_controller, &g_weapon}) {
        ref->set(nullptr);
    }
    for (Ref& part : g_bends) {
        part.set(nullptr);
    }
    g_design = nullptr;
    g_open = g_unworked = g_spent = g_falling = g_rackWasBack = g_atPump = false;
    g_holds = Holds::Nothing;
    g_rackAt = g_draw = g_crankTurn = 0;
    g_swingEnds = g_thrownOut = -1e9;
}

Object* ammo() {
    return unity::field<Object*>(g_weapon.get(), api.ranged_ammo);
}
int rounds() {
    return ammo() != nullptr ? unity::field<int>(ammo(), api.ammo_count) : 0;
}
bool full() {
    return ammo() == nullptr || rounds() >= unity::field<int>(ammo(), api.ammo_capacity);
}

void follow(const aim::Gun& gun) {
    if (gun.controller == g_controller.get() && gun.weapon == g_weapon.get() &&
        (g_design != nullptr) == (g_config.manualReload && g_config.arms)) {
        return;
    }
    const Design* design = designOf(gun.controller);
    if (design == nullptr && g_design == nullptr) {
        return;
    }
    forget();
    if (design == nullptr) {
        return;
    }
    g_controller.set(gun.controller);
    g_weapon.set(gun.weapon);
    g_design = design;
    Object* model = api.Component_get_transform(gun.weapon);
    for (int i = 0; i < 2; ++i) {
        g_ammo[i].transform.set(findPart(model, design->ammo[i]));
        g_rack[i].set(findPart(model, design->rack[i]));
    }
    g_cylinder.transform.set(findPart(model, design->cylinder));
    g_port.transform.set(findPart(model, design->port));
    g_crank.set(findPart(model, design->crank));
    for (size_t i = 0; i < design->bends.size(); ++i) {
        g_bends[i].set(findPart(model, design->bends[i].part));
    }
    if (design->crank != nullptr) {
        g_wound = rounds() > 0 ? 1.0f : 0.0f;
        g_unworked = g_wound < 1;
    }
    if (isBow(*design)) {
        g_ammo[0].take(); // it is moved in every frame from now on
    }
    LOG_INFO("Worked by hand: %s", design->controller);
}

bool ready() {
    return g_design != nullptr && isAlive(g_controller.get()) && isAlive(g_weapon.get());
}

// The game goes on loading bows by itself, one arrow ahead. That one is only seen once the hand has laid it on.
bool nocked() { return g_nockedBow.get() != nullptr && g_nockedBow.get() == g_weapon.get(); }

// A magazine that was dropped still counts what is in it, so there is always one to put back.
bool ammoAtBelt() {
    if (!g_ammo[0].alive() || ammo() == nullptr || ((g_design->drops || g_design->cylinder != nullptr) && !g_open)) {
        return false;
    }
    if (isBow(*g_design) && (nocked() || rounds() > 0)) {
        return !nocked();
    }
    if (g_config.infiniteAmmo) {
        return true; // the gun is always full then, loading it can still be tried
    }
    return (g_design->drops && rounds() > 0) || (!full() && api.Ammo_IsAvailableInInventory(ammo()));
}

bool atBelt(const xr::Frame& frame) {
    const Pose neck{(frame.head * Pose{kNeck, {}}).position, {}};
    const Vec3 at = frame.hands[0].grip.position - neck.position;
    return at.y < kBeltTop && at.y > kBeltBottom && std::hypot(at.x, at.z) < kBeltAround;
}

// From the right hand to the left one, seen from the root. Taken from the controllers.
Vec3 across() { return rotate(conjugate(g_root.rotation), g_leftAt - g_gun.controllerAt); }

// The same along the barrel. The game moves the model in the hand when it aims or draws, the barrel stays.
Vec3 acrossBarrel() { return rotate(conjugate(g_gun.barrel.rotation), g_leftAt - g_gun.controllerAt); }

// The palm of the left hand seen from the root. The arms of the character may be too short for where the hands of the
// player are, so they can meet the gun on screen or in reality.
Vec3 leftInRoot(bool drawn) {
    return drawn ? (inverse(g_root) * Pose{g_palm, {}}).position : (inverse(g_root) * Pose{g_gun.palm, {}}).position + across();
}

// How far the hand is from a place on the weapon, which may extend some way along the barrel.
float distanceTo(Vec3 place, float along = 0) {
    const auto distance = [&](Vec3 hand) {
        const Vec3 offset = hand - place;
        return length(offset - g_design->ahead * std::clamp(dot(offset, g_design->ahead), -along, along));
    };
    return std::min(distance(leftInRoot(true)), distance(leftInRoot(false)));
}

Vec3 inRoot(Vec3 world) { return (inverse(g_root) * Pose{world, {}}).position; }

Vec3 supportPalm() { return (poseFrom(g_design->support) * Pose{kLeftPalm, {}}).position; }

// The string is drawn straight back. In the animations of the game it goes sideways too, to where the hand happens to
// be, and the arrow would not point where it flies.
float drawLength() { return length(g_design->nock[1] - g_design->nock[0]); }
Vec3 nockAt(float draw) { return g_design->nock[0] - g_design->ahead * (drawLength() * draw); }

Vec3 crankKnob() {
    const float turn = g_crankTurn * kDegrees;
    return kCrankAxis + Vec3{kCrankKnob, std::sin(turn) * kCrankRadius, std::cos(turn) * kCrankRadius};
}

float crankHand() { // degrees, the way the crank counts
    const Vec3 at = leftInRoot(false) - kCrankAxis;
    return std::hypot(at.y, at.z) > kCrankInner ? std::atan2(at.y, at.z) / kDegrees : g_crankTurn + g_crankOffset;
}

Vec3 portPlace() {
    return g_port.alive() ? g_port.pose().position : g_ammo[0].home().position;
}

void placeSpent();
void bend(float drawn);

void takeAmmoParts() {
    if (!g_ammo[0].moved) {
        g_thrownOut = -1e9;
        placeSpent();
        g_ammo[0].take();
        if (g_ammo[1].alive()) {
            g_ammo[1].take();
            g_follower = inverse(g_ammo[0].pose()) * g_ammo[1].pose();
        }
    }
}

void giveAmmoPartsBack() {
    g_ammo[0].giveBack();
    g_ammo[1].giveBack();
}

void insert() {
    g_holds = Holds::Nothing;
    g_falling = false;
    giveAmmoPartsBack();
    const int before = rounds();
    if (!full()) {
        api.RangedWeaponController_ReloadAmmo(g_controller.get(), g_weapon.get(), g_design->single);
    }
    if (g_design->drops) {
        g_open = false;
    }
    if (g_design->rack[0] != nullptr && isAlive(g_rack[0].get())) {
        g_unworked = true;
    }
    haptics::pulse(0, 0.6f, 30);
    haptics::pulse(1, 0.4f, 30);
    LOG_INFO("Ammunition in the gun, %d rounds before, %d now%s", before, rounds(), g_unworked ? ", to be worked" : "");
}

void close() {
    g_open = false;
    if (g_holds == Holds::Ammo) {
        g_holds = Holds::Nothing;
    }
    giveAmmoPartsBack();
    g_cylinder.giveBack();
    haptics::pulse(1, 0.5f, 25);
    LOG_INFO("Cylinder closed, %d rounds", rounds());
}

// Where something in the hand is, with this rotation.
Pose inFingers(Quat rotation) {
    return {(g_leftBone * Pose{g_design->grip->at, {}}).position - rotate(rotation, g_design->ammoHeld), rotation};
}
Vec3 fingers() { return (g_leftBone * Pose{g_design->grip->at, {}}).position; }

Pose fallen() {
    const float t = static_cast<float>((nowMs() - g_fallSince) * 0.001);
    Pose at = g_fallFrom;
    at.position.y -= 0.5f * 9.81f * t * t;
    g_falling = nowMs() - g_fallSince < kFallMs;
    return at;
}

// Turned with the controller like the gun is turned with the other one, so holding both alike makes it fit.
Quat withController(const aim::Hand& left, Quat inGun) {
    return left.ray.rotation * conjugate(g_gun.barrel.rotation) * inGun;
}

void take(Holds what) {
    g_holds = what;
    g_atPump = what == Holds::Support && g_design->rackIsSupport;
    g_grabbed = acrossBarrel();
    g_rackFrom = g_rackAt;
    g_draw = 0;
    g_swingEnds = -1e9;
    g_crankOffset = 0;
    if (what == Holds::Crank) {
        g_crankOffset = wrapDegrees(crankHand() - g_crankTurn);
    }
    haptics::pulse(0, 0.35f, 20);
    LOG_INFO("Left hand: %s", what == Holds::Ammo ? "ammunition from the belt" : kHoldNames[static_cast<int>(what)]);
}

// The arrow in the hand, on the string, which has placed it already, or nowhere.
void placeArrow(const aim::Hand& left) {
    Part& arrow = g_ammo[0];
    if (g_holds == Holds::Ammo) {
        g_falling = false;
        const Vec3 nock = g_design->nock[0];
        if (distanceTo(nock) < kInsertReach || length(inRoot(fingers()) - nock) < kInsertReach) {
            g_nockedBow.set(g_weapon.get());
            LOG_INFO("Laid on the string");
            haptics::pulse(1, 0.3f, 20);
            take(Holds::String); // the same hand can go on and draw
            bend(0);
        } else {
            arrow.place(inFingers(withController(left, g_root.rotation * poseFrom(g_design->bends[0].slack).rotation)));
        }
    } else if (g_falling) {
        arrow.place(fallen());
    }
    const bool seen = g_holds == Holds::Ammo || g_falling || nocked();
    arrow.show(seen);
    if (!seen) {
        api.Transform_set_localScale(arrow.transform.get(), {0, 0, 0}); // the animations write it too
    }
}

// The magazine out of the gun: in the hand, falling or gone.
void placeAmmo(const aim::Hand& left) {
    if (g_holds == Holds::Ammo) {
        takeAmmoParts();
        g_falling = false;
        const Pose at = inFingers(withController(left, g_ammo[0].home().rotation));
        if (distanceTo(inRoot(portPlace())) < kInsertReach) {
            insert();
            return;
        }
        for (Part& part : g_ammo) {
            part.show(true);
        }
        g_ammo[0].place(at);
        g_ammo[1].place(at * g_follower);
        if (g_design->drops) {
            g_ammo[1].show(false);
        }
        return;
    }
    if (g_falling) {
        const Pose at = fallen();
        g_ammo[0].place(at);
        g_ammo[1].place(at * g_follower);
        return;
    }
    if (g_design->drops && g_open) {
        g_ammo[0].show(false);
        g_ammo[1].show(false);
    } else if (g_ammo[0].moved) {
        giveAmmoPartsBack();
    }
}

void placeSpent() {
    if (!g_design->showsSpent || !g_ammo[0].alive() || g_ammo[0].moved) {
        return; // the same part is in the hand
    }
    Pose at = g_root * Pose{g_design->spentAt, {}};
    const float t = static_cast<float>((nowMs() - g_thrownOut) * 0.001);
    if (t * 1000 < kThrownMs) {
        at = g_thrownFrom;
        at.position = at.position + rotate(at.rotation, kThrown) * t;
        at.position.y -= 0.5f * 9.81f * t * t;
        at.rotation = at.rotation * fromEuler(kThrownSpin * t, kThrownSpin * 0.3f * t, 0);
    }
    g_ammo[0].place(at);
}

using PlaySoundFunction = void(Object*, il2cpp::String*, const MethodInfo*);
PlaySoundFunction* g_originalPlaySound = nullptr;

void hookedPlaySound(Object* self, il2cpp::String* path, const MethodInfo* method) {
    if (path != nullptr && ready() && g_design->sounds[0] != nullptr) {
        const std::string name = il2cpp::toUtf8(path);
        if (name == g_design->sounds[0] || name == g_design->sounds[1]) {
            return; // the hand makes it
        }
    }
    g_originalPlaySound(self, path, method);
}

void playSound(int which) {
    if (g_design->sounds[which] != nullptr) {
        api.Sounds_playAt(unity::text(g_design->sounds[which]), api.Component_get_transform(g_weapon.get()));
    }
}

bool holdsRack() { return g_holds == Holds::Rack || g_atPump; }

// How far the left hand has come back along the barrel since it closed.
float pulled() { return g_grabbed.z - acrossBarrel().z; }

void moveRack() {
    if (!isAlive(g_rack[0].get())) {
        return;
    }
    const float travel = g_design->rackTravel;
    if (holdsRack()) {
        // One that has nothing to do is locked, or a hand that only holds the gun would rattle it.
        const float free = g_unworked || g_rackAt > 0 || !g_design->rackEach ? 0.0f : kLocked;
        g_rackAt = std::clamp(g_rackFrom + pulled() - free, 0.0f, travel);
    } else if (g_design->rackSprings) {
        g_rackAt = 0;
    }
    if (g_rackAt > travel * kMoveBack) {
        if (!g_rackWasBack) {
            playSound(0);
            haptics::pulse(0, 0.5f, 25);
            haptics::pulse(1, 0.3f, 25);
        }
        g_rackWasBack = true;
        if (std::exchange(g_spent, false)) {
            g_thrownOut = nowMs();
            g_thrownFrom = g_root * Pose{g_design->spentAt, {}};
            LOG_INFO("Empty case thrown out");
        }
    } else if (g_rackWasBack && g_rackAt < travel * kMoveHome) {
        g_rackWasBack = false;
        playSound(1);
        haptics::pulse(0, 0.7f, 30);
        haptics::pulse(1, 0.5f, 30);
        if (std::exchange(g_unworked, false)) {
            LOG_INFO("Worked, the gun is ready");
        }
    }
    // The game works them in its own animations too, which would do it without the hand.
    if (!g_design->rackEach && !holdsRack() && g_rackAt <= 0) {
        return;
    }
    const Quat lift = g_design->rackTurns ? fromEuler(0, 0, kBoltLift * std::min(g_rackAt / kBoltLiftWay, 1.0f)) : Quat{};
    for (int i = 0; i < 2; ++i) {
        if (isAlive(g_rack[i].get())) {
            place(g_rack[i].get(), g_root * Pose{g_design->rackAt[i] - g_design->ahead * g_rackAt, lift});
        }
    }
}

void bend(float drawn) {
    for (size_t i = 0; i < g_design->bends.size(); ++i) {
        if (isAlive(g_bends[i].get())) {
            const Pose a = poseFrom(g_design->bends[i].slack);
            Pose b = poseFrom(g_design->bends[i].drawn);
            if (isBow(*g_design)) {
                // Straightened as much as the part goes along with the string.
                const float along = std::min(length(b.position - a.position) / drawLength(), 1.0f);
                b.position = b.position + (nockAt(1) - g_design->nock[1]) * along;
                if (along > kWithString && angleBetween(a.rotation, b.rotation) < kArrowTurn * kDegrees) {
                    b.rotation = a.rotation;
                }
            }
            place(g_bends[i].get(), g_root * Pose{a.position + (b.position - a.position) * drawn,
                                                        blend(a.rotation, b.rotation, drawn)});
        }
    }
}

// Felt by the hand that pulls, each time the way has grown by another `step`.
void tick(float before, float now, float step, float strength) {
    if (std::floor(now / step) > std::floor(before / step)) {
        haptics::pulse(0, strength, 15);
    }
}

void moveString() {
    if (isBow(*g_design)) {
        if (g_holds == Holds::String) {
            const float before = g_draw;
            g_draw = std::clamp(pulled() / drawLength(), 0.0f, 1.0f);
            tick(before, g_draw, 0.1f, 0.1f + 0.3f * g_draw);
        }
        bend(g_draw); // also without the hand, or the game would fetch the next arrow and draw it back
        return;
    }
    if (!isAlive(g_crank.get())) {
        return;
    }
    if (g_holds == Holds::Crank) {
        const float turn = wrapDegrees(crankHand() - g_crankOffset - g_crankTurn);
        g_crankTurn = wrapDegrees(g_crankTurn + turn);
        // Over the top towards the player winds. The other way it runs free, a ratchet holds the string.
        if (turn > 0 && g_wound < 1) {
            const float before = g_wound;
            g_wound = std::min(g_wound + turn / kWinding, 1.0f);
            tick(before, g_wound, 30 / kWinding, 0.15f + 0.2f * g_wound);
            if (g_wound >= 1) {
                g_unworked = false;
                LOG_INFO("Wound, the string is drawn");
                haptics::both(0.6f, 40);
            }
        }
    }
    bend(g_wound);
    place(g_crank.get(), g_root * Pose{kCrankAxis, fromEuler(-g_crankTurn, 0, 0)});
}

void placeCylinder() {
    if (g_cylinder.alive() && g_open) {
        g_cylinder.take();
        // To the left, about an axis along the barrel.
        const Quat swing = g_gun.barrel.rotation * fromEuler(0, 0, kCylinderOpen) * conjugate(g_gun.barrel.rotation);
        Pose at = g_cylinder.home();
        at.rotation = swing * at.rotation;
        g_cylinder.place(at);
    }
}

bool steers() {
    return g_design != nullptr && g_design->steers && (g_holds == Holds::Support || g_holds == Holds::String);
}

void letGo() {
    if (steers()) {
        g_swingEnds = nowMs() + (g_holds == Holds::String ? kAfterShotMs : 0) + kReturnMs;
    }
    const Holds held = std::exchange(g_holds, Holds::Nothing);
    g_atPump = false;
    if (held == Holds::Ammo && g_ammo[0].moved) {
        g_falling = true; // nothing is lost, it was never taken out of the backpack
        g_fallSince = nowMs();
        g_fallFrom = g_ammo[0].pose();
    } else if (held == Holds::String) {
        LOG_INFO("String let go at %.0f percent", g_draw * 100);
        if (g_draw >= kDrawnEnough) {
            haptics::pulse(0, 0.5f, 25);
        } else {
            unity::field<bool>(g_controller.get(), api.rangedController_charging) = false; // as the game cancels it
        }
        g_draw = 0;
    }
}

using ReloadActionFunction = void(Object*, void*, const MethodInfo*); // the structure comes as a pointer
ReloadActionFunction* g_originalReloadAction = nullptr;

bool loadsByHand(Object* controller) {
    const Design* design = designOf(controller);
    return design != nullptr && design->ammo[0] != nullptr && !isBow(*design);
}

void hookedReloadAction(Object* self, void* context, const MethodInfo* method) {
    if (!loadsByHand(self)) {
        g_originalReloadAction(self, context, method);
    }
}

using SetReloadingFunction = void(Object*, bool, const MethodInfo*);
SetReloadingFunction* g_originalSetReloading = nullptr;

// Also reached without the button, after a change of ammunition.
void hookedSetReloading(Object* self, bool on, const MethodInfo* method) {
    g_originalSetReloading(self, on && !loadsByHand(self), method);
}

} // namespace

bool install() {
    return hook("RangedWeaponController.OnReloadAction", api.RangedWeaponController_OnReloadAction.address(),
                &hookedReloadAction, &g_originalReloadAction) &&
           hook("RangedWeaponController.SetIsReloading", api.RangedWeaponController_SetIsReloading.address(),
                &hookedSetReloading, &g_originalSetReloading) &&
           hook("FMOD_AnimationEventHandler.playFMODEvent", api.AnimationSounds_play.address(), &hookedPlaySound,
                &g_originalPlaySound);
}

void button() {
    if (!ready() || g_holds == Holds::Rack) {
        return;
    }
    if (g_design->cylinder != nullptr && g_cylinder.alive()) {
        if (g_open) {
            close();
        } else {
            g_open = true;
            g_opened = nowMs();
            haptics::pulse(1, 0.35f, 25);
            LOG_INFO("Cylinder open, %d rounds", rounds());
        }
    } else if (g_design->drops && !g_open && g_ammo[0].alive()) {
        takeAmmoParts();
        g_open = g_falling = true;
        g_fallSince = nowMs();
        g_fallFrom = g_ammo[0].pose();
        haptics::pulse(1, 0.35f, 25);
        LOG_INFO("Magazine dropped, %d rounds in it", rounds());
    }
}

bool grab(const xr::Frame& frame) {
    if (!ready() || !g_handSeen || g_holds != Holds::Nothing) {
        return false;
    }
    // The nearest of what can be held.
    Holds nearest = Holds::Nothing;
    float best = kReach;
    const auto offer = [&](Holds what, float distance) {
        if (distance < best) {
            best = distance;
            nearest = what;
        }
    };
    const bool string = isBow(*g_design);
    if (string) {
        if (nocked()) {
            offer(Holds::String, distanceTo(g_design->nock[0], 0.04f));
        }
    } else {
        const float back = g_design->rackIsSupport ? g_rackAt : 0.0f;
        offer(Holds::Support, distanceTo(supportPalm() - g_design->ahead * back, g_design->steers ? 0.08f : 0.0f));
    }
    if (g_design->rack[0] != nullptr && !g_design->rackIsSupport && !g_open && isAlive(g_rack[0].get())) {
        offer(Holds::Rack, distanceTo(g_design->rackGrip - g_design->ahead * g_rackAt, 0.02f));
    }
    if (isAlive(g_crank.get())) {
        offer(Holds::Crank, distanceTo(crankKnob()));
    }
    if (nearest == Holds::Nothing) {
        const bool missed = !g_open && distanceTo(string ? g_design->nock[0] : supportPalm(), 0.15f) < kClearOfGun;
        if (missed || !atBelt(frame) || !ammoAtBelt()) {
            return false;
        }
        nearest = Holds::Ammo;
    }
    take(nearest);
    return true;
}

void update(const xr::Frame& frame, bool gripHeld) {
    if (!ready()) {
        return;
    }
    if (!gripHeld && g_holds != Holds::Nothing) {
        letGo();
    }
    if (g_design->cylinder != nullptr && g_open && nowMs() - g_opened > kFlickAfterMs && g_holds == Holds::Nothing) {
        const xr::Hand& hand = frame.hands[1];
        if (hand.valid && std::abs(dot(hand.turning, rotate(hand.aim.rotation, {0, 0, 1}))) > kFlickSpeed) {
            close();
        }
    }
}

void shot() {
    if (!ready()) {
        return;
    }
    g_nockedBow.set(nullptr);
    if (g_design->crank != nullptr) {
        g_wound = 0;
        g_unworked = true;
    } else if (g_design->rackEach) {
        g_unworked = true;
        g_spent = g_design->showsSpent;
        if (g_atPump) { // the hand is on it already
            g_grabbed = acrossBarrel();
            g_rackFrom = g_rackAt;
        }
    }
}

bool apart(Object* transform) {
    for (const Part& part : g_ammo) {
        if (part.moved && part.alive() && api.Transform_IsChildOf(transform, part.transform.get())) {
            return true;
        }
    }
    return false;
}

bool inHand() {
    return ready();
}

bool supports() {
    return ready() && (g_holds == Holds::Support || g_holds == Holds::Rack);
}

bool handBusy() {
    return g_holds != Holds::Nothing;
}

bool blocksTrigger() {
    return ready() && (isBow(*g_design) || g_open || g_unworked || g_rackAt > g_design->rackTravel * kMoveHome);
}

bool armed() {
    return ready() && !blocksTrigger() && rounds() > 0;
}

bool drawing() {
    return ready() && g_holds == Holds::String;
}

bool draws() {
    return drawing() && rounds() > 0;
}

bool arrowAway() {
    return ready() && isBow(*g_design) && !nocked();
}

Quat steadied(Quat barrel, Vec3 across) {
    if (steers() && ready() && length(across) > 0.05f) {
        // The line between the hands when the grip closed is kept, so that taking hold does not move the gun. What
        // slides along the barrel since does not count.
        Vec3 line = g_grabbed;
        if (g_holds == Holds::String) {
            line.z -= drawLength() * g_draw;
        } else if (g_atPump) {
            line.z -= g_rackAt - g_rackFrom;
        }
        g_swing = turnBetween(rotate(barrel, line), across) * barrel;
        g_swing = conjugate(barrel) * g_swing;
        return barrel * g_swing;
    }
    const float left = static_cast<float>((g_swingEnds - nowMs()) / kReturnMs);
    return left > 0 ? barrel * blend({}, g_swing, std::min(left, 1.0f)) : barrel;
}

bool attach(const Pose& barrel, aim::Hand& left) {
    if (!ready() || g_holds == Holds::Nothing || g_holds == Holds::Ammo || !left.tracked) {
        return false;
    }
    const Pose root = barrel * g_rootInBarrel;
    const auto palmOn = [&](Vec3 place) {
        left.wrist.position = (root * Pose{place, {}}).position - rotate(left.wrist.rotation, kLeftPalm);
    };
    switch (g_holds) {
    case Holds::Support: {
        Pose hand = poseFrom(g_design->support);
        if (g_atPump) {
            hand.position = hand.position - g_design->ahead * g_rackAt;
        }
        left.wrist = root * hand;
        break;
    }
    case Holds::String: {
        Pose hand = poseFrom(g_design->nockHand);
        hand.position = hand.position + nockAt(g_draw);
        left.wrist = root * hand;
        break;
    }
    case Holds::Rack:
        palmOn(g_design->rackGrip - g_design->ahead * g_rackAt);
        break;
    default:
        palmOn(crankKnob());
        break;
    }
    return true;
}

void placed(const aim::Hand& left) {
    aim::Gun gun;
    if (!aim::held(gun)) {
        if (g_design != nullptr) {
            forget();
        }
        two_hands::fingers(left.bone);
        return;
    }
    follow(gun);
    if (!ready()) {
        two_hands::fingers(left.bone);
        return;
    }
    g_gun = gun;
    g_root = poseOf(api.Component_get_transform(gun.weapon));
    g_rootInBarrel = inverse(gun.barrel) * g_root;
    g_handSeen = left.tracked && left.bone != nullptr;
    if (g_handSeen) {
        g_leftBone = poseOf(left.bone);
        g_palm = (g_leftBone * Pose{kLeftPalm, {}}).position;
        g_leftAt = left.controller;
    } else if (g_holds != Holds::Nothing) {
        letGo();
    }
    placeCylinder();
    if (g_ammo[0].alive() && !isBow(*g_design)) {
        placeAmmo(left);
    }
    moveRack();
    placeSpent();
    moveString();
    if (g_ammo[0].alive() && isBow(*g_design)) {
        placeArrow(left);
    }
    grasp::close(0, left.bone, g_holds == Holds::Ammo ? g_design->grip : nullptr, g_holds == Holds::Nothing);
    // Where the hand would be if it had stayed on what it holds.
    if (g_holds == Holds::Support || g_holds == Holds::Rack || g_holds == Holds::Crank) {
        const Vec3 part = g_holds == Holds::Support ? supportPalm() - g_design->ahead * (g_atPump ? g_rackAt : 0.0f)
                          : g_holds == Holds::Rack  ? g_design->rackGrip - g_design->ahead * g_rackAt
                                                    : crankKnob();
        if (length(leftInRoot(false) - part) > kLetGo) {
            LOG_INFO("The left hand was pulled off");
            letGo();
        }
    }
}

} // namespace sonsvr::reload
