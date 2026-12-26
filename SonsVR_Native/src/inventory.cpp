#include "inventory.h"

#include "clock.h"
#include "config.h"
#include "gameplay.h"
#include "haptics.h"
#include "hook.h"
#include "log.h"
#include "panel.h"
#include "pointer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>

namespace sonsvr::inventory {

namespace {

using il2cpp::Object;
using il2cpp::Ref;
using unity::api;
using unity::isAlive;

constexpr int kLookupFrames = 30;

Ref g_pack, g_snapping, g_groundRenderers, g_arrow;
bool g_open = false, g_groundHidden = false, g_arrowHidden = false;
int g_lookup = 0, g_arrowLookup = 0;

bool g_lifted = false;
Vec3 g_baseLocal, g_applied;

Ref g_rayCamera, g_rayEvents, g_ray;
float g_holdAngle = 0; // what the game had
bool g_wide = false;
Pose g_used;           // the ray the game got
bool g_leftHand = false; // it had to be the left one
bool g_onItem = false; // and whether it meets something to act on
bool g_touching = false; // the hand is on an item of the quick select bag

Object* transformOf(Object* component) {
    return api.Component_get_transform(component);
}

void setEnabled(Object* behaviour, bool enabled) {
    if (isAlive(behaviour) && api.Behaviour_get_enabled(behaviour) != enabled) {
        api.Behaviour_set_enabled(behaviour, enabled);
    }
}

bool find(Object* player) {
    if (isAlive(g_pack.get())) {
        return true;
    }
    if (!isAlive(player) || --g_lookup > 0) {
        return false;
    }
    g_lookup = kLookupFrames;
    Object* cursor = api.GameObject_GetComponentInChildren(player, api.InventoryCursorController, true);
    Object* pack = isAlive(cursor) ? api.Transform_get_parent(transformOf(cursor)) : nullptr;
    if (!isAlive(pack)) {
        return false;
    }
    g_pack.set(pack);
    g_snapping.set(api.Component_GetComponent(cursor, api.LayoutItemCursorSnapping));
    Object* ground = api.Transform_Find(pack, unity::text("FakeGround"));
    g_groundRenderers.set(isAlive(ground)
                              ? reinterpret_cast<Object*>(api.GameObject_GetComponentsInChildren(
                                    api.Component_get_gameObject(ground), api.Renderer, true))
                              : nullptr);
    LOG_INFO("Backpack found");
    return true;
}

// Only what is drawn: its colliders are what the player and the items stand on.
void showGround(bool visible) {
    if (g_groundHidden == !visible) {
        return;
    }
    g_groundHidden = !visible;
    if (auto* list = reinterpret_cast<il2cpp::Array*>(g_groundRenderers.get())) {
        for (int i = 0; i < il2cpp::arrayLength(list); ++i) {
            if (isAlive(il2cpp::arrayItem(list, i))) {
                api.Renderer_set_enabled(il2cpp::arrayItem(list, i), visible);
            }
        }
    }
}

// Highest solid ground under the layout, sampled in the middle and at four points around it.
bool probeGround(Object* player, Vec3 around, float& height) {
    constexpr float kAbove = 2.0f, kBelow = 5.0f;
    bool found = false;
    for (int sample = 0; sample < 5; ++sample) {
        Vec3 from = around + Vec3{0, kAbove, 0};
        if (sample > 0) {
            const float angle = static_cast<float>(sample - 1) * 90.0f * kDegrees;
            from = from + Vec3{std::cos(angle), 0, std::sin(angle)} * g_config.inventoryProbeRadius;
        }
        float remaining = kAbove + kBelow;
        // What belongs to the player, the backpack included, is stepped through.
        for (int step = 0; step < 8 && remaining > 0; ++step) {
            unity::RaycastHit hit;
            if (!api.Physics_Raycast(from, {0, -1, 0}, &hit, remaining, ~0, unity::kIgnoreTriggers)) {
                break;
            }
            Object* collider = api.RaycastHit_get_collider(&hit);
            if (!isAlive(collider) ||
                !api.Transform_IsChildOf(transformOf(collider), api.GameObject_get_transform(player))) {
                height = found ? std::max(height, hit.point.y) : hit.point.y;
                found = true;
                break;
            }
            remaining -= from.y - hit.point.y + 0.01f;
            from.y = hit.point.y - 0.01f;
        }
    }
    return found;
}

// Raises the layout out of snow, grass and slopes. The ground is only probed when the game has put the
// layout somewhere, and always from that place, so the result cannot creep up.
void lift(Object* player) {
    Object* pack = g_pack.get();
    if (g_config.inventoryLift <= 0) {
        return;
    }
    Vec3 at = api.Transform_get_position(pack);
    if (g_lifted && length(at - g_applied) < 0.01f) {
        return;
    }
    g_lifted = true;
    g_baseLocal = api.Transform_get_localPosition(pack);
    float ground = 0;
    if (g_config.inventoryAdaptiveLift && probeGround(player, at, ground)) {
        at.y = std::max(at.y, ground);
    }
    at.y += g_config.inventoryLift;
    api.Transform_set_position(pack, at);
    g_applied = api.Transform_get_position(pack);
    LOG_INFO("Backpack raised by %.2f m", length(api.Transform_get_localPosition(pack) - g_baseLocal));
}

// The arrow of the game stays in the middle of the view, which is not where the beam points.
void hideArrow() {
    if (!isAlive(g_arrow.get())) {
        if (--g_arrowLookup > 0) {
            return;
        }
        g_arrowLookup = kLookupFrames;
        g_arrow.set(api.GameObject_Find(unity::text("PlayerStandin/PlayerUI/ScreenSpaceCanvas/SoftwareCursor")));
    }
    if (isAlive(g_arrow.get()) && api.GameObject_get_activeSelf(g_arrow.get())) {
        api.GameObject_SetActive(g_arrow.get(), false);
        g_arrowHidden = true;
    }
}

enum class Target { Nothing, Item, Gear, Mat };

// What the ray meets first. `at` is where.
Target strike(Object* events, const Pose& ray, Vec3& at) {
    unity::RaycastHit hit;
    if (!api.Physics_Raycast(ray.position, rotate(ray.rotation, {0, 0, 1}), &hit,
                             unity::field<float>(events, api.mouseEvents_range),
                             unity::field<int>(events, api.mouseEvents_layerMask), unity::kDefaultTriggers)) {
        return Target::Nothing;
    }
    at = hit.point;
    Object* collider = api.RaycastHit_get_collider(&hit);
    if (!isAlive(collider)) {
        return Target::Nothing;
    }
    static Ref lastCollider; // the name is a new string every time it is asked for
    static Target lastTarget = Target::Item;
    if (lastCollider.get() != collider) {
        const std::string name = il2cpp::toUtf8(api.Object_get_name(collider));
        lastTarget = name == "IngredientProgress" || name == "CraftCog" ? Target::Gear
                     : name == "Mat"                                    ? Target::Mat
                                                                        : Target::Item;
        lastCollider.set(collider);
    }
    return lastTarget;
}

// The gear does nothing while the mat is empty; the game tests the same list.
bool gearInUse() {
    Object* crafting = api.CraftingSystem_get_Instance();
    Object* ingredients = isAlive(crafting) ? unity::field<Object*>(crafting, api.crafting_ingredients) : nullptr;
    constexpr int kListSize = 0x18;
    return ingredients != nullptr && unity::field<int>(ingredients, kListSize) > 0;
}

// The game lays things out for a view from above. From the side they are thin and hard to hit, and the
// invisible gear of an empty mat stands in front of them. So that gear is passed, by starting the ray behind
// it, and when no item is on the ray the nearest one beside it is taken.
Pose settle(Object* events, const Pose& ray) {
    constexpr float kStep = 1.2f; // degrees
    constexpr int kRings = 3, kDirections = 8;
    const bool gear = gearInUse();
    const auto pass = [&](Pose& way) {
        Vec3 at;
        Target target = strike(events, way, at);
        for (int parts = 0; target == Target::Gear && !gear && parts < 4; ++parts) {
            way.position = at + rotate(way.rotation, {0, 0, 0.01f});
            target = strike(events, way, at);
        }
        return target;
    };
    Pose straight = ray;
    const Target ahead = pass(straight);
    g_onItem = ahead == Target::Item || (ahead == Target::Gear && gear);
    if (g_onItem) {
        return straight;
    }
    for (int ring = 1; ring <= kRings; ++ring) {
        for (int i = 0; i < kDirections; ++i) {
            const float around = 360.0f / kDirections * static_cast<float>(i) * kDegrees;
            const float off = kStep * static_cast<float>(ring);
            Pose beside{ray.position, ray.rotation * fromEuler(off * std::sin(around), off * std::cos(around), 0)};
            if (pass(beside) == Target::Item) {
                g_onItem = true;
                return beside;
            }
        }
    }
    return straight;
}

// The beam ends where the ray of the game does: on an item, otherwise on the flat ground of the layout.
void drawBeam(xr::Frame& frame, Object* events, const xr::Hand& hand, const Pose& toTracking) {
    const Vec3 direction = rotate(g_used.rotation, {0, 0, 1});
    const float range = unity::field<float>(events, api.mouseEvents_range);
    const Vec3 from = (inverse(toTracking) * hand.aim).position; // the ray may start further on
    float distance = -1;
    Vec3 at;
    if (strike(events, g_used, at) != Target::Nothing) {
        distance = length(at - from);
    } else if (g_open && isAlive(g_pack.get()) && direction.y < -1e-3f) {
        distance = (api.Transform_get_position(g_pack.get()).y - from.y) / direction.y;
    }
    const bool landed = distance > 0 && distance < range;
    xr::Beam& beam = frame.pointers.beams[pointer::activeHand()];
    beam.visible = true;
    beam.from = hand.aim.position;
    beam.to = beam.from + rotate((toTracking * g_used).rotation, {0, 0, landed ? distance : std::min(range, 2.5f)});
    if (landed) {
        frame.pointers.dotVisible = true;
        frame.pointers.dot = {beam.to, lookAlong(beam.to - frame.head.position)};
    }
}

// What the fingers or the palm are on, and where. On several, the one whose middle is nearest to the fingers.
Object* touched(Object* events, const Pose& hand, Vec3& at) {
    // Seen from the bone of the left hand: the tips of the fingers and the thumb, the middle of the fingers, the palm.
    constexpr Vec3 kSkin[] = {{0.039f, 0.168f, -0.029f}, {0.048f, 0.173f, 0.0f},    {0.040f, 0.164f, 0.022f},
                              {0.042f, 0.129f, 0.046f},  {0.061f, 0.096f, -0.053f}, {0.009f, 0.129f, -0.034f},
                              {0.010f, 0.137f, -0.007f}, {0.004f, 0.128f, 0.017f},  {0.020f, 0.085f, 0.0f}};
    constexpr Vec3 kMiddle{0.03f, 0.125f, 0.0f}, kFingers{0.026f, 0.160f, -0.003f};
    constexpr float kHand = 0.11f, kTouch = 0.02f; // metres: around the middle, thickness of a finger and a little more
    const Vec3 fingers = (hand * Pose{kFingers, {}}).position;
    auto* list = api.Physics_OverlapSphere((hand * Pose{kMiddle, {}}).position, kHand,
                                           unity::field<int>(events, api.mouseEvents_layerMask), unity::kDefaultTriggers);
    Object* nearest = nullptr;
    float best = 0;
    for (int i = 0; list != nullptr && i < il2cpp::arrayLength(list); ++i) {
        Object* collider = il2cpp::arrayItem(list, i);
        if (!isAlive(collider)) {
            continue;
        }
        float gap = kTouch;
        Vec3 contact;
        for (const Vec3 point : kSkin) {
            const Vec3 skin = (hand * Pose{point, {}}).position, surface = api.Collider_ClosestPoint(collider, skin);
            if (length(surface - skin) < gap) {
                gap = length(surface - skin);
                contact = surface;
            }
        }
        if (gap >= kTouch) {
            continue;
        }
        const float distance = gap + length(api.Collider_get_bounds(collider).center - fingers) * 0.1f;
        if (nearest == nullptr || distance < best) {
            nearest = collider;
            best = distance;
            at = contact;
        }
    }
    return nearest;
}

// A ray that meets this before anything else. It starts right outside of it, because one from the inside would
// miss it, and comes from another side when a neighbour is in the way.
bool rayThrough(Object* events, Object* collider, Vec3 hand, Pose& ray) {
    const unity::Bounds bounds = api.Collider_get_bounds(collider);
    const float outside = length(bounds.extents) + 0.02f;
    const Vec3 ways[] = {bounds.center - hand, {0, -1, 0}, {0, 0, 1}, {1, 0, 0}, {0, 0, -1}, {-1, 0, 0}, {0, 1, 0}};
    // The middle of the bounds may be a gap, in something bent. The place the hand is at is not.
    for (const Vec3 through : {bounds.center, api.Collider_ClosestPoint(collider, hand)}) {
        for (const Vec3& way : ways) {
            if (length(way) < 0.01f) {
                continue;
            }
            const Vec3 direction = way * (1 / length(way));
            const Vec3 from = through - direction * outside;
            unity::RaycastHit hit;
            if (api.Physics_Raycast(from, direction, &hit, unity::field<float>(events, api.mouseEvents_range),
                                    unity::field<int>(events, api.mouseEvents_layerMask), unity::kDefaultTriggers) &&
                api.RaycastHit_get_collider(&hit) == collider) {
                ray = {from, lookAlong(direction)};
                return true;
            }
        }
    }
    return false;
}

void (*g_originalItemEnabled)(Object*, const il2cpp::MethodInfo*) = nullptr;

// The game only gives a collider to items close to its own cursor, which stays where it is while a beam
// points somewhere else. With this reach every item can be pointed at. The mouse is not affected: what it
// points at is always close to that cursor.
void hookedItemEnabled(Object* self, const il2cpp::MethodInfo* method) {
    constexpr float kEverywhere = 1000.0f;
    unity::field<float>(self, api.layoutItem_reach) = kEverywhere;
    g_originalItemEnabled(self, method);
}

uint64_t (*g_originalInfoPosition)(const il2cpp::MethodInfo*) = nullptr;

// What the game says about an item appears next to its cursor, which can be anywhere, half off the panel
// too. Beside the middle of the view it is always readable and does not cover the item.
uint64_t hookedInfoPosition(const il2cpp::MethodInfo* method) {
    if (!isAlive(g_rayEvents.get())) {
        return g_originalInfoPosition(method);
    }
    const float at[2] = {static_cast<float>(api.Screen_get_width()) * 0.62f,
                         static_cast<float>(api.Screen_get_height()) * 0.5f};
    uint64_t packed;
    std::memcpy(&packed, at, sizeof(packed));
    return packed;
}

} // namespace

bool install() {
    return hook("HudGui.GetContextWindowScreenPosition", api.HudGui_GetContextWindowScreenPosition.address(),
                &hookedInfoPosition, &g_originalInfoPosition) &&
           hook("InventoryLayoutItem.OnEnable", api.InventoryLayoutItem_OnEnable.address(), &hookedItemEnabled,
                &g_originalItemEnabled);
}

namespace {

// A tick when the hand comes to an item. One item can have several shapes to point at, and at its edge the ray goes
// back and forth: neither may make the controller buzz.
void feelItem(Object* shape, int hand) {
    constexpr double kAwayMs = 300, kApartMs = 100;
    static Object* felt = nullptr; // only compared
    static double seen = 0, ticked = 0;
    Object* parent = api.Transform_get_parent(api.GameObject_get_transform(shape));
    Object* item = parent != nullptr ? parent : shape;
    const double now = nowMs();
    if ((item != felt || now - seen > kAwayMs) && now - ticked > kApartMs) {
        ticked = now;
        haptics::pulse(hand, 0.15f, 15);
    }
    felt = item;
    seen = now;
}

// Takes the ray of this camera over. Null when it has none.
Object* takeRay(Object* camera, int hand) {
    if (g_rayCamera.get() != camera) {
        castFromMouse();
        g_rayCamera.set(camera);
        g_rayEvents.set(api.Component_GetComponent(camera, api.CameraMouseEvents));
        LOG_INFO("This camera %s", isAlive(g_rayEvents.get()) ? "can point at things" : "has no pointing ray");
        if (isAlive(g_rayEvents.get())) {
            // For small movements the game keeps the last ray, fixed to the camera: it would follow the head.
            // With a gamepad it also searches around the ray, with a mouse it does not. settle() always does.
            g_holdAngle = std::exchange(unity::field<float>(g_rayEvents.get(), api.mouseEvents_holdAngle), 0.0f);
            g_wide = std::exchange(unity::field<bool>(g_rayEvents.get(), api.mouseEvents_wide), false);
        }
    }
    Object* events = g_rayEvents.get();
    if (!isAlive(events)) {
        return nullptr;
    }
    if (!isAlive(g_ray.get())) {
        Object* object = il2cpp::newObject(api.GameObject);
        api.GameObject_ctor(object, unity::text("SonsVR ray"));
        api.Object_DontDestroyOnLoad(object);
        g_ray.set(api.GameObject_get_transform(object));
    }
    static Object* last = nullptr; // only compared
    Object* selected = unity::field<Object*>(events, api.mouseEvents_selected);
    if (selected != last) {
        last = selected;
        std::string name = "nothing";
        if (isAlive(selected)) {
            name = il2cpp::toUtf8(api.Object_get_name(selected));
            Object* parent = api.Transform_get_parent(api.GameObject_get_transform(selected));
            if (isAlive(parent)) {
                name += " of " + il2cpp::toUtf8(api.Object_get_name(parent));
            }
        }
        LOG_INFO("Pointing at %s, mat %s", name.c_str(), gearInUse() ? "in use" : "empty");
    }
    if (isAlive(selected)) {
        feelItem(selected, hand);
    }
    return events;
}

void giveRay(Object* events, const Pose& ray) {
    g_used = ray;
    api.Transform_set_position(g_ray.get(), g_used.position);
    api.Transform_set_rotation(g_ray.get(), g_used.rotation);
    if (unity::field<Object*>(events, api.mouseEvents_rayOverride) != g_ray.get()) {
        il2cpp::setReference(events, api.mouseEvents_rayOverride, g_ray.get());
    }
    unity::field<bool>(events, api.mouseEvents_rayOverrideVrOnly) = false;
}

} // namespace

Object* castFrom(Object* camera, const Pose& ray) {
    Object* events = takeRay(camera, pointer::activeHand());
    if (events != nullptr) {
        giveRay(events, settle(events, ray));
    }
    return events;
}

void castFromMouse() {
    if (isAlive(g_rayEvents.get())) {
        unity::field<bool>(g_rayEvents.get(), api.mouseEvents_rayOverrideVrOnly) = true;
        il2cpp::setReference(g_rayEvents.get(), api.mouseEvents_rayOverride, nullptr);
        unity::field<float>(g_rayEvents.get(), api.mouseEvents_holdAngle) = g_holdAngle;
        unity::field<bool>(g_rayEvents.get(), api.mouseEvents_wide) = g_wide;
    }
    g_rayEvents.set(nullptr);
    g_rayCamera.set(nullptr);
    g_onItem = g_touching = false;
    if (std::exchange(g_leftHand, false)) {
        pointer::useHand(gameplay::mainHand());
    }
}

void point(xr::Frame& frame, Object* camera, const Pose& toWorld) {
    pointer::useHand(0);
    g_leftHand = true;
    const xr::Hand& hand = frame.hands[pointer::activeHand()];
    if (!hand.valid) {
        castFromMouse();
        return;
    }
    if (Object* events = castFrom(camera, toWorld * hand.aim)) {
        hideArrow();
        drawBeam(frame, events, hand, inverse(toWorld));
    }
}

void reach(Object* camera, const Pose* hand) {
    Object* events = takeRay(camera, 0);
    if (events == nullptr) {
        return;
    }
    hideArrow();
    Pose ray{{0, 5000, 0}, lookAlong({0, 1, 0})}; // at nothing
    Vec3 at;
    Object* item = hand != nullptr ? touched(events, *hand, at) : nullptr;
    g_touching = item != nullptr && rayThrough(events, item, at, ray);
    g_onItem = false; // there is nothing to drop here, the back button closes the bag
    giveRay(events, ray);
}

bool touching() {
    return g_touching && isAlive(g_rayEvents.get()) &&
           isAlive(unity::field<Object*>(g_rayEvents.get(), api.mouseEvents_selected));
}

void update(xr::Frame& frame, Object* camera, Object* player, const Pose& toWorld, const Pose& head) {
    if (!g_open) {
        g_open = true;
        g_lookup = g_arrowLookup = 0;
        LOG_INFO("Backpack opened");
    }
    const bool found = find(player);
    if (found) {
        showGround(false);
        lift(player);
        setEnabled(g_snapping.get(), false); // helps a gamepad from item to item, fights a beam
    }
    const xr::Hand& hand = frame.hands[pointer::activeHand()];
    const bool pointing = g_config.inventoryLaser && hand.valid;
    const Pose ray = pointing ? toWorld * hand.aim : head; // without a controller the eyes do it
    Object* events = castFrom(camera, ray);
    if (pointing && found && events != nullptr) {
        hideArrow();
        drawBeam(frame, events, hand, inverse(toWorld));
    }
}

void close() {
    if (!g_open) {
        return;
    }
    g_open = false;
    showGround(true);
    setEnabled(g_snapping.get(), true);
    if (g_lifted && isAlive(g_pack.get()) && length(api.Transform_get_position(g_pack.get()) - g_applied) < 0.01f) {
        api.Transform_set_localPosition(g_pack.get(), g_baseLocal);
    }
    g_lifted = false;
    if (g_arrowHidden && isAlive(g_arrow.get()) && panel::menuOpen()) {
        api.GameObject_SetActive(g_arrow.get(), true); // a menu took over; in play the arrow stays away
    }
    g_arrowHidden = false;
    castFromMouse();
    LOG_INFO("Backpack closed");
}

bool busy() {
    return g_onItem || gearInUse();
}

Object* pack() {
    return isAlive(g_pack.get()) ? g_pack.get() : nullptr;
}

} // namespace sonsvr::inventory
