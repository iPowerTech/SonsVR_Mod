#include "gameplay.h"

#include "aim.h"
#include "building.h"
#include "clock.h"
#include "config.h"
#include "grasp.h"
#include "hands.h"
#include "haptics.h"
#include "input.h"
#include "inventory.h"
#include "log.h"
#include "player.h"
#include "pointer.h"
#include "reach.h"
#include "reload.h"
#include "throwing.h"
#include "two_hands.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace sonsvr::gameplay {

namespace {

constexpr float kStickDead = 0.1f;
constexpr float kLetGo = 0.75f; // fraction of a threshold at which a held direction is let go
constexpr double kBothSticksMs = 120; // for the second stick to follow, when both are meant
constexpr float kJumpSpeed = 1.5f, kJumpPause = 0.8f;      // metres per second, seconds
constexpr float kSwingSpeed = 3.5f, kSwingEnd = 1.2f, kSwingPause = 0.2f;
// A blade counts where it hits, not where it is held. In the frame of the grip.
constexpr float kBladeSpeed = 3.0f, kBladeEnd = 1.5f;
constexpr Vec3 kBladeTip{0, 0.25f, 0.3f};
constexpr float kShoulderReach = 0.25f; // metres
constexpr float kShoulderFront = 0.08f; // a hand further forward is aiming, not reaching for something
constexpr double kLongPressMs = 600;    // the stick that opens the menu
constexpr double kPullMs = 650;         // what the game wants held for "use" and "open", and a bit
constexpr double kAimAfterMs = 250;     // a grip that took something with a weapon in hand aims from then on
constexpr double kCarryMs = 500;        // a grip held for this long lets go of what it took when it opens
constexpr double kPickupMs = 1500;      // for the character to pick something up
constexpr double kKeepMs = 400;         // a grip that opens this soon after the thing came to the hand was a pull
constexpr double kLowerMs = 120;        // for the game to stop aiming, or the path of a throw would stay on screen
constexpr double kDropRetryMs = 700;
constexpr int kDropTries = 3;
constexpr double kEarlyGripMs = 250;    // a hand may close a little before it is on the item

// Remembers whether it is held: a thumb resting on the line would otherwise make the key flicker.
struct Latch {
    bool held = false;
    bool update(float value, float threshold) {
        held = value > (held ? threshold * kLetGo : threshold);
        return held;
    }
};

// Both sticks pressed together open the settings, so a single one has to wait a moment. With a second
// meaning for a long press, the first one has to wait for the stick to be let go.
struct StickPress {
    input::Button button;
    bool hasLong = false;
    input::Button longButton = input::kStart;
    bool down = false, sent = false, both = false;
    double since = 0;

    void update(bool pressed, bool other) {
        const double now = nowMs();
        if (pressed && !down) {
            since = now;
            sent = both = false;
        }
        both |= pressed && other;
        const double held = now - since;
        if (pressed && !both && hasLong) {
            if (!sent && held >= kLongPressMs) {
                sent = true;
                input::tap(longButton);
            }
        } else if (pressed && !both && held >= kBothSticksMs) {
            sent = true;
            input::hold(button, true);
        } else if (!pressed && down && !sent && !both) {
            input::tap(button);
        }
        down = pressed;
    }
};

// The grip of the main hand, or of the other one for what it touches. A pull takes, uses or opens what is in front of
// the player, whatever length of press the game wants for it. Held, it aims a weapon, or carries what it took until it
// is let go: then that falls to the ground. A pull that ends when the thing has just come to the hand takes it for keeps,
// into the backpack where that is possible.
struct Grab {
    enum class Way { None, Game, Pull, Aim };
    Way way = Way::None;
    bool weapon = false, watching = false, took = false;
    double since = 0, released = 0, dropped = 0;
    double aimAfter = kAimAfterMs;
    int tries = 0;
    int hand = 1;
    hands::Load before, load;
    bool picked = false;  // an item of the right hand, which this grip took
    bool seeking = false; // it may still come to the hand
    double pickedAt = 0, from = 0; // `from`: since when things were taken with this grip
    const il2cpp::Object* kind = nullptr; // what was in the hand then
    int carrier = 1;                      // the grip that took it: the other one may take more meanwhile
    bool carrying = false;                // that grip is closed
    double opened = 0;                    // when it opened, and how fast the hand with the item was
    Vec3 speed;

    void press(int with) {
        const double now = nowMs();
        const bool still = picked && hands::holdsNew(from, kind); // closed again before it could fall
        const Grab last = *this;
        const hands::Offer offer = hands::offered();
        *this = {};
        since = now;
        picked = still;
        pickedAt = still ? last.pickedAt : now;
        carrier = still ? last.carrier : with;
        carrying = still ? last.carrying : true;
        opened = last.opened;
        speed = last.speed;
        from = still ? last.from : now;
        kind = still ? last.kind : hands::kindHeld();
        hand = with;
        weapon = hand == mainHand() && hands::weapon() && !hands::inVehicle();
        before = hands::carried();
        if (offer.own || (offer.tap && offer.hold)) {
            way = Way::Game; // the game tells short from long itself
        } else if (offer.hold) {
            way = Way::Pull;
            input::tap(input::kSouth, kPullMs);
            aimAfter += kPullMs; // aiming would interrupt it
        } else if (offer.tap) {
            way = Way::Pull;
            input::tap(input::kSouth);
        } else {
            way = weapon ? Way::Aim : Way::Game;
        }
        if (offer.tap || offer.hold) {
            haptics::pulse(hand, 0.3f, 20);
        }
        watching = offer.tap || offer.hold; // logs are taken with the long press
        seeking = still || (watching && before.amount == 0 && !before.body);
        LOG_INFO("Grip: %s%s%s offered, %s", offer.tap ? "tap " : "", offer.hold ? "hold " : "", offer.own ? "own " : "",
                 weapon ? "weapon in hand" : "no weapon");
    }

    // With both grips, the left one first. Returns whether to aim.
    bool update(const bool (&grips)[2]) {
        const double now = nowMs();
        const bool held = grips[hand];
        if (held) {
            input::hold(input::kSouth, way == Way::Game);
        } else if (way != Way::None) {
            way = Way::None;
            released = now;
            watching = watching && released - since >= kCarryMs; // a short pull keeps it
            took = took && released - since >= kCarryMs;
        }
        if (watching && !took) {
            const hands::Load current = hands::carried();
            if (current.moreThan(before)) {
                took = true;
                load = current;
                haptics::pulse(hand, 0.4f, 25);
                LOG_INFO("Grip took something");
            } else if (!held && now - released > kPickupMs) {
                watching = false;
            }
        }
        if (took && !held && now - dropped > kDropRetryMs) {
            // Not while the character is still picking it up: the game ignores that.
            if (hands::carried() != load || tries >= kDropTries) {
                took = watching = false;
            } else {
                ++tries;
                dropped = now;
                input::tap(input::kEast);
                LOG_INFO("Grip opened, dropping it");
            }
        }
        carryItem(grips[carrier], now);
        if (hands::stick()) {
            return false; // aiming with a stick is blocking, and the game builds nothing meanwhile
        }
        if (picked) {
            return carrying && carrier == mainHand() && now - pickedAt > kAimAfterMs && hands::weapon();
        }
        return held && weapon && (way == Way::Aim || (way == Way::Pull && !took && now - since > aimAfter));
    }

    void carryItem(bool held, double now) {
        if (carrying && !held) {
            opened = now;
            speed = reach::speed(1);
        }
        carrying = held;
        if (took || (picked && !hands::holdsNew(from, kind))) {
            picked = seeking = false; // carried like a log, or thrown, used up or put away
        }
        if (seeking && !picked) {
            seeking = held || now - opened < kPickupMs;
            picked = seeking && hands::holdsNew(from, kind);
            if (picked) {
                pickedAt = now;
                haptics::pulse(1, 0.4f, 25);
                LOG_INFO("Grip took an item");
            }
        }
        if (!picked || held) {
            return;
        }
        if (throwing::threw(opened)) {
            picked = seeking = false;
        } else if (now - opened > kLowerMs && now - dropped > kDropRetryMs && !two_hands::holding() && !hands::busy()) {
            dropped = now;
            const bool pulled = opened - pickedAt < kKeepMs, stored = hands::canStore();
            if (tries++ >= kDropTries || (pulled && !stored)) {
                picked = seeking = false; // the game wants it to stay, or the player to carry it
            } else if (!pulled && stored && hands::canDrop()) {
                LOG_INFO("Grip opened, dropping the item");
                hands::drop(speed);
            } else {
                LOG_INFO("Grip opened, putting the item away");
                input::tap(input::kEast); // the game drops what cannot be stored
            }
        }
    }
};

// The hand that acts and the other one. All of this file is written for a right-handed player.
struct Sides {
    const xr::Hand &main, &off;
    float side; // 1 when the main hand is the right one
    const xr::Hand& right() const { return side > 0 ? main : off; }
    const xr::Hand& left() const { return side > 0 ? off : main; }
};
Sides sidesOf(const xr::Frame& frame) {
    const int main = mainHand();
    return {frame.hands[main], frame.hands[1 - main], main == 1 ? 1.0f : -1.0f};
}

// In the backpack the hand with the beam does everything: its trigger takes, its grip is the other action on the
// item, its lower button drops. The first press of the other hand only takes the beam over.
struct BeamHand {
    enum Button { Trigger, Grip, Lower, kButtons };
    Latch trigger[2], grip[2];
    bool down[2][kButtons] = {}, ignored[2][kButtons] = {};
    bool open = false;

    void update(const xr::Frame& frame) {
        const bool opening = !std::exchange(open, true);
        const int active = pointer::activeHand();
        const int other = 1 - active;
        const bool free = !acts(active, Trigger) && !acts(active, Grip) && !acts(active, Lower);
        bool pressed = false;
        for (int i = 0; i < 2; ++i) {
            const xr::Hand& hand = frame.hands[i];
            const bool now[kButtons] = {trigger[i].update(hand.trigger, 0.6f), grip[i].update(hand.squeeze, 0.6f),
                                        hand.primary};
            for (int button = 0; button < kButtons; ++button) {
                const bool fresh = now[button] && !down[i][button];
                // What was held while the backpack opened does nothing in it either.
                ignored[i][button] = now[button] && (ignored[i][button] || (fresh && (opening || i == other)));
                if (fresh && !ignored[i][button] && inventory::busy()) {
                    haptics::pulse(i, 0.3f, 20);
                }
                pressed |= fresh && !opening && i == other;
                down[i][button] = now[button];
            }
        }
        if (frame.hands[other].valid && ((pressed && free) || !frame.hands[active].valid)) {
            pointer::useHand(other);
            LOG_INFO("Beam: %s hand", other == 1 ? "right" : "left");
        }
    }
    bool acts(int hand, Button button) const { return down[hand][button] && !ignored[hand][button]; }
    bool acts(Button button) const { return acts(pointer::activeHand(), button); }
};

struct State {
    BeamHand beam;
    Latch aside, along, run, crouch;
    // Of the main hand first.
    Latch grip[2], trigger[2];
    bool wasGrip[2] = {};
    bool gripShoulder[2] = {};
    Mode mode = Mode::Play;
    Grab grab;
    double bagGrip = -1e9; // when the left grip closed
    bool bagTaken = false;
    bool aiming = false;
    bool wasReload = false, reloadWithGrip = false;
    bool buildArmed = true;
    bool wasPulled = false;
    double pulledAt = -1e9;
    bool running = false;
    float jumpPause = 0, swingPause = 0;
    bool ducking = false;
    bool swinging = false, striking = false;
    bool wasBack = false, leaving = false;
    StickPress mainStick{input::kLeft}, offStick{input::kRight, true};
};
State g_state;
bool g_stopped = true;
bool g_menuArmed = false;

// A grip pressed on a shoulder fetches what hangs there: with the main hand the radio on the other shoulder and
// the notebook on its own, with the other hand the map on the shoulder of the main one. Radio and map have no
// gamepad button, so those two are keys.
bool reachShoulder(const xr::Frame& frame, const Sides& sides, bool main) {
    const Pose heading{frame.head.position, yawOnly(frame.head.rotation)};
    Vec3 at = (inverse(heading) * (main ? sides.main : sides.off).grip).position;
    at.x *= sides.side;
    if (at.z > kShoulderFront) {
        return false;
    }
    const bool mainShoulder = length(at - Vec3{0.2f, -0.25f, -0.05f}) < kShoulderReach;
    const bool offShoulder = length(at - Vec3{-0.2f, -0.25f, -0.05f}) < kShoulderReach;
    if (main && offShoulder && (!mainShoulder || at.x < 0)) {
        input::tap(input::kT);
        LOG_INFO("Main hand on the other shoulder: radio");
        return true;
    }
    if (main && mainShoulder) {
        input::tap(input::kUp);
        LOG_INFO("Main hand on its shoulder: notebook");
        return true;
    }
    if (!main && mainShoulder) {
        input::tap(input::kM);
        LOG_INFO("Other hand on the shoulder of the main one: map");
        return true;
    }
    return false;
}

void grips(const xr::Frame& frame, const Sides& sides, Mode mode) {
    State& s = g_state;
    bool plain[2] = {}, pressed[2] = {};
    for (int i = 0; i < 2; ++i) {
        const xr::Hand& hand = i == 0 ? sides.main : sides.off;
        const bool now = s.grip[i].update(hand.squeeze, 0.6f);
        pressed[i] = now && !s.wasGrip[i];
        if (pressed[i]) {
            // What the hand touches comes first, or the belt would get in the way of things on the ground.
            const int side = i == 0 ? mainHand() : 1 - mainHand();
            const hands::Offer offer = hands::offered();
            const bool touches = hand.valid && mode == Mode::Play && reach::touching(side) && (offer.tap || offer.hold);
            // The left hand of the body, for left-handed players too. A gun at the shoulder comes before what hangs there.
            s.gripShoulder[i] = hand.valid && !touches && &hand == &frame.hands[0] && mode == Mode::Play &&
                                (reload::grab(frame) || two_hands::grab());
            if (touches && i == 1) {
                s.grab.press(side);
            }
            if (hand.valid && mode != Mode::Backpack && mode != Mode::Bag && !s.gripShoulder[i] && !touches) {
                s.gripShoulder[i] = reachShoulder(frame, sides, i == 0);
                if (s.gripShoulder[i]) {
                    haptics::pulse(side, 0.3f, 20);
                }
            }
        }
        s.wasGrip[i] = now;
        plain[i] = now && !s.gripShoulder[i];
    }
    const bool leftHeld = mode == Mode::Play && s.wasGrip[mainHand() == 0 ? 0 : 1];
    reload::update(frame, leftHeld);
    two_hands::update(leftHeld);
    if (mode != Mode::Play) {
        // Nothing to aim at and nothing to carry: a grip confirms.
        s.grab = {};
        s.aiming = false;
        if (mode == Mode::Bag) {
            // The left hand of the body, for left-handed players too. It takes one item each time it closes.
            const int left = mainHand() == 0 ? 0 : 1;
            if (pressed[left]) {
                s.bagGrip = nowMs();
            }
            const bool was = std::exchange(s.bagTaken, plain[left] && (s.bagTaken || (inventory::touching() &&
                                                                       nowMs() - s.bagGrip < kEarlyGripMs)));
            if (s.bagTaken && !was) {
                haptics::pulse(0, 0.4f, 25);
                LOG_INFO("Took it out of the bag by hand");
            }
            return;
        }
        s.bagTaken = false;
        if (mode == Mode::Backpack) {
            input::hold(input::kSouth, s.beam.acts(BeamHand::Grip)); // closes the hints of the game
            return;
        }
        const bool trigger = mode == Mode::Notebook && (sides.main.trigger > 0.6f || sides.off.trigger > 0.6f);
        input::hold(input::kSouth, plain[0] || plain[1] || trigger);
        return;
    }
    s.bagTaken = false;
    if (pressed[0] && plain[0]) {
        s.grab.press(mainHand());
    }
    const int left = mainHand() == 0 ? 0 : 1;
    s.aiming = s.grab.update({plain[left], plain[1 - left]});
}

void sticks(const xr::Frame& frame, const Sides& sides) {
    State& s = g_state;
    const Vec2 walk = sides.off.stick, look = sides.main.stick;
    // Sideways has to be asked for, or every walk straight ahead would drift. Nothing competes with
    // forward and back.
    const bool aside = s.aside.update(std::abs(walk.x), g_config.strafeThreshold);
    const bool along = s.along.update(std::abs(walk.y), kStickDead);
    input::stick({aside ? walk.x : 0.0f, along ? walk.y : 0.0f});

    // The same stick turns the player, hence the high threshold.
    const bool push = s.run.update(look.y, g_config.runCrouchThreshold);
    if (push && std::abs(look.x) < 0.3f) {
        s.running = true;
    }
    if (walk.y < 0 || (std::abs(walk.x) < 0.15f && std::abs(walk.y) < 0.15f)) {
        s.running = false;
    }
    input::hold(input::kLeftStick, push || s.running);
    // Letting the stick go would make a character stand up that crouches because the player does.
    const bool duck = s.crouch.update(-look.y, g_config.runCrouchThreshold);
    s.ducking = duck && (s.ducking || !player::crouching());
    input::hold(input::kRightStick, s.ducking);

    // One step for each push, so that a piece can be lined up a face at a time.
    if (!stickIsBuilding(frame) || std::abs(look.x) < 0.35f) {
        s.buildArmed = true;
    } else if (s.buildArmed) {
        s.buildArmed = false;
        input::tap(look.x < 0 ? input::kLeftShoulder : input::kRightShoulder);
        LOG_INFO("Rotate the piece %s", look.x < 0 ? "left" : "right");
    }
}

void gestures(const Sides& sides, float dt) {
    State& s = g_state;
    s.jumpPause = std::max(0.0f, s.jumpPause - dt);
    s.swingPause = std::max(0.0f, s.swingPause - dt);
    const xr::Hand &main = sides.main, &off = sides.off;
    if (player::crouching()) {
        s.jumpPause = kJumpPause; // getting up raises both hands too
    }
    if (main.valid && off.valid && s.jumpPause <= 0 && main.velocity.y > kJumpSpeed && off.velocity.y > kJumpSpeed) {
        s.jumpPause = kJumpPause;
        input::tap(input::kNorth);
        LOG_INFO("Jump: %.1f and %.1f m/s", off.velocity.y, main.velocity.y);
    }
    const bool blade = hands::blade();
    // The character holds it in the right hand, for left-handed players too.
    const xr::Hand& arm = blade && mainHand() == 0 ? off : main;
    float speed = 0;
    if (arm.valid) {
        const Vec3 tip = blade ? cross(arm.turning, rotate(arm.grip.rotation, kBladeTip)) : Vec3{};
        speed = blade && two_hands::holding() ? length(two_hands::headVelocity(sides.right(), sides.left()))
                                              : length(arm.velocity + tip);
    }
    if (throwing::aiming()) {
        s.swingPause = kSwingPause; // the arm is throwing, not striking
    }
    if (!s.swinging && speed > (blade ? kBladeSpeed : kSwingSpeed) && s.swingPause <= 0) {
        s.swinging = true;
        s.swingPause = kSwingPause;
        s.striking = blade;
        if (blade) {
            hands::strike(true);
        }
        LOG_INFO("Swing: %.1f m/s%s", speed, blade ? ", blade" : "");
    } else if (s.swinging && (speed < (s.striking ? kBladeEnd : kSwingEnd) || s.striking != blade)) {
        s.swinging = false;
        if (std::exchange(s.striking, false)) {
            hands::strike(false);
        }
    }
}

} // namespace

int mainHand() {
    return g_config.leftHanded ? 0 : 1;
}

void update(const xr::Frame& frame, Mode mode, float dt) {
    static int lastMain = 1;
    if (mainHand() != lastMain) {
        lastMain = mainHand();
        pointer::useHand(lastMain);
        LOG_INFO("Main hand: %s", lastMain == 1 ? "right" : "left");
    }
    const bool backpack = mode == Mode::Backpack || mode == Mode::Bag;
    State& s = g_state;
    s.mode = mode;
    if (g_stopped) {
        // Whatever is still down from the menu that just closed has to be let go first.
        for (const xr::Hand& hand : frame.hands) {
            if (hand.trigger > 0.2f || hand.squeeze > 0.2f || hand.primary || hand.secondary || hand.menu ||
                hand.stickClick) {
                return;
            }
        }
        g_stopped = false;
    }
    const Sides sides = sidesOf(frame);
    const xr::Hand &main = sides.main, &off = sides.off;
    if (mode == Mode::Backpack) {
        s.beam.update(frame);
    } else {
        s.beam = {};
    }
    const hands::Load load = hands::carried();
    const bool bare = (mode == Mode::Play || mode == Mode::Bag) && load.amount == 0 && !load.body && !hands::inVehicle();
    for (int i = 0; i < 2; ++i) {
        const xr::Hand& hand = frame.hands[i];
        grasp::controls(i, bare && hand.valid && hands::itemIn(i) == nullptr, hand.trigger, hand.squeeze);
    }
    sticks(frame, sides);
    grips(frame, sides, mode);
    gestures(sides, dt);
    // The game tells short from long presses itself.
    // With the other grip it is the third action of what is held, such as the zoom of the GPS. Decided when it
    // is pressed. In the backpack the button also switches between clothes and items.
    if (main.secondary && !s.wasReload) {
        s.reloadWithGrip = !backpack && off.squeeze > 0.5f && !reload::handBusy() && !two_hands::holding();
        if (mode == Mode::Play && !s.reloadWithGrip) {
            reload::button();
        }
    }
    s.wasReload = main.secondary;
    input::hold(input::kWest, main.secondary && !s.reloadWithGrip);
    input::hold(input::kSelect, main.secondary && (backpack || s.reloadWithGrip));
    input::hold(input::kNorth, main.primary && mode != Mode::Backpack);
    input::hold(input::kDown, off.secondary);
    // In the backpack the game drops the item under the beam or clears the mat with this button. With neither
    // it goes back, like everywhere else. Then it has to be let go before it means anything again.
    const bool back = mode == Mode::Backpack ? s.beam.acts(BeamHand::Lower) : off.primary;
    if (back && !s.wasBack) {
        s.leaving = backpack && !inventory::busy();
        if (s.leaving) {
            input::tap(input::kDown);
        }
    }
    s.wasBack = back;
    input::hold(input::kEast, back && !s.leaving);
    input::hold(input::kStart, frame.hands[0].menu); // only the left controller has one
    s.mainStick.update(main.stickClick, off.stickClick);
    s.offStick.update(off.stickClick, main.stickClick);

    const float second = s.trigger[1].update(off.trigger, 0.6f) || s.aiming ? 1.0f : 0.0f;
    // A blade hits by touching. The game only hears of the trigger where that means something else, or it would
    // play its animation.
    const bool pulled = s.trigger[0].update(main.trigger, 0.6f);
    const bool touching = mode == Mode::Play && hands::blade() && !hands::inVehicle();
    bool wanted = touching ? pulled && (hands::offered().attack || (second > 0 && hands::spear()))
                                 : pulled || (s.swinging && (!hands::weapon() || hands::tool()));
    if (mode == Mode::Play && reload::blocksTrigger()) {
        wanted = reload::draws(); // the game shoots a bow when the button is let go
    }
    const bool canThrow = mode == Mode::Play && !hands::inVehicle();
    bool attack = false;
    if (throwing::update(frame.hands[1], frame.head.rotation, canThrow, second > 0, s.aiming, pulled, attack)) {
        wanted = attack;
    }
    // The game confirms a structure of the book only when the button is released quickly.
    constexpr double kShortMs = 80;
    if (pulled && !s.wasPulled) {
        s.pulledAt = nowMs();
    }
    s.wasPulled = pulled;
    if (mode == Mode::Play && building::placing()) {
        wanted = nowMs() - s.pulledAt < kShortMs;
    }
    if (wanted && mode != Mode::Backpack) {
        hands::attackAsked();
    }
    aim::trigger(wanted && mode == Mode::Play);
    const float first = wanted ? 1.0f : 0.0f;
    if (mode == Mode::Notebook) {
        input::triggers(0, 0);
    } else if (mode == Mode::Bag) {
        input::triggers(s.bagTaken ? 1.0f : 0.0f, frame.hands[0].trigger > 0.6f ? 1.0f : 0.0f);
    } else if (mode == Mode::Backpack) {
        input::triggers(s.beam.acts(BeamHand::Trigger) ? 1.0f : 0.0f, s.beam.acts(BeamHand::Grip) ? 1.0f : 0.0f);
    } else {
        input::triggers(second, first);
    }
    input::flush();
}

void stop() {
    if (!g_stopped) {
        g_stopped = true;
        if (g_state.striking) {
            hands::strike(false);
        }
        g_menuArmed = false;
        g_state = {};
        input::releaseAll();
    }
}

void menuButtons(const xr::Frame& frame, bool active) {
    const Sides sides = sidesOf(frame);
    static double since = 0;
    if (!sides.off.stickClick || sides.main.stickClick) {
        since = nowMs();
    }
    const bool back = sides.off.primary || frame.hands[0].menu || nowMs() - since >= kLongPressMs;
    const bool confirm = sides.main.squeeze > 0.6f || sides.off.squeeze > 0.6f;
    g_menuArmed = active && (g_menuArmed || (!back && !confirm && !sides.off.stickClick)); // not with what opened it
    input::hold(input::kEscape, g_menuArmed && back);
    input::hold(input::kE, g_menuArmed && confirm);
    input::flush();
}

bool stickIsBuilding(const xr::Frame& frame) {
    // The grip of a hand that holds a weapon has nothing to do with building, and the player goes on turning.
    return g_config.buildRotateWithGrip && sidesOf(frame).off.squeeze > 0.5f && !reload::inHand() && !two_hands::holding();
}

bool bagInHand() {
    return g_state.mode == Mode::Bag;
}

bool playing() {
    return !g_stopped && g_state.mode == Mode::Play;
}

bool inBackpack() {
    return g_state.mode == Mode::Backpack;
}

bool running() {
    return g_state.running;
}

} // namespace sonsvr::gameplay
