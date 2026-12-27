#include "solid.h"

#include "clock.h"
#include "config.h"
#include "gameplay.h"
#include "hands.h"
#include "haptics.h"
#include "log.h"
#include "reload.h"
#include "two_hands.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sonsvr::solid {

namespace {

using il2cpp::Object;
using il2cpp::Ref;
using unity::api;
using unity::isAlive;

constexpr int kMaxParts = 5;
constexpr float kRounding = 0.0005f; // the engine's, far from the middle of the world
constexpr float kStuck = 0.02f;
constexpr float kStep = 0.03f; // metres, about as thin as the things that must not be jumped over
constexpr int kMaxSteps = 12;
constexpr float kSkin = 0.01f; // how deep a contact is left, so that it does not flicker
constexpr float kBite = 0.05f; // the same for a blow: the game notices it by the overlap
constexpr float kSkinSpeed = 0.3f; // metres per second from one to the other
constexpr float kTooFar = 0.5f;    // metres from the controller at which the weapon goes through after all
constexpr float kHandle = 0.015f;  // half the thickness of a handle
constexpr float kThinnest = 0.004f; // half
constexpr Vec3 kPalm[2] = {{0.03f, 0.095f, 0.005f}, {0, -0.09f, 0.03f}}; // seen from the bones of the hands
constexpr int kIgnoreRaycastLayer = 2, kImpulse = 1;

// A box that belongs to the weapon.
struct Part {
    Ref transform;
    Vec3 center, half; // in its axes, metres
    Ref probe, probeCollider; // the same box for the engine to measure with
    Pose inHand;
};

struct Obstacle {
    Object* collider;
    Object* body; // to be pushed, null for what does not move
    Pose pose;
};
std::vector<Obstacle> g_obstacles;

// A hand and what it holds.
struct Held {
    const int side; // 0 left, 1 right, 2 on both arms
    Part parts[kMaxParts];
    int count = 0;
    const Object* item = nullptr; // only compared
    size_t pieces = 0;            // of the model, and their sizes added up: tells when it has changed
    float size = 0;
    float reach = 0;              // of the item from the hand
    Pose hand;
    bool valid = false, through = false;
    float skin = kSkin;
    double last = 0, tried = 0;
    Pose asked;           // where the controller had the hand in the previous frame
    int touching = -1;    // the part that met something in this frame
    Vec3 touchWay;        // out of it
    double touchedAt = -1e9;
    float slid = 0;       // metres since the last tick

    void feel(const Pose& wanted, const Pose& before, float dt);

    void addPart(Object* transform, Vec3 center, Vec3 half, const char* what);
    bool measure(Object* bone);
    void follow(Object* bone);
    bool moveOut(Pose& at, const Pose& from, float dt);
    float deepest(const Pose& at) const;
    Pose hold(const Pose& wanted, Object* bone, Object* player, const Object* now);
};
Held g_held[3]{{0}, {1}, {kCarried}};
constexpr const char* kNames[] = {"Left hand", "Right hand", "Both arms"};

Pose poseOf(Object* transform) {
    return {api.Transform_get_position(transform), api.Transform_get_rotation(transform)};
}

Vec3 scaled(Vec3 v, Vec3 s) { return {v.x * s.x, v.y * s.y, v.z * s.z}; }
Vec3 positive(Vec3 v) { return {std::abs(v.x), std::abs(v.y), std::abs(v.z)}; }

void Held::addPart(Object* transform, Vec3 center, Vec3 half, const char* what) {
    if (count == kMaxParts) {
        return;
    }
    Part& part = parts[count];
    part.transform.set(transform);
    part.center = center;
    part.half = {std::max(half.x, kThinnest), std::max(half.y, kThinnest), std::max(half.z, kThinnest)};
    if (!isAlive(part.probe.get())) {
        // Far below everything: only its shape counts, the engine is told where to think of it.
        Object* object = il2cpp::newObject(api.GameObject);
        api.GameObject_ctor(object, unity::text("SonsVR held shape"));
        api.Object_DontDestroyOnLoad(object);
        api.GameObject_set_layer(object, kIgnoreRaycastLayer);
        api.Transform_set_position(api.GameObject_get_transform(object),
                                   {0, -5000.0f - 10.0f * static_cast<float>(count + side * kMaxParts), 0});
        part.probe.set(object);
        part.probeCollider.set(api.GameObject_AddComponent(object, api.BoxCollider));
        api.Collider_set_isTrigger(part.probeCollider.get(), true);
    }
    api.BoxCollider_set_size(part.probeCollider.get(), part.half * 2.0f);
    ++count;
    LOG_INFO("%s: %s '%s' %.0f x %.0f x %.0f cm", kNames[side], what, il2cpp::toUtf8(api.Object_get_name(transform)).c_str(),
             part.half.x * 200, part.half.y * 200, part.half.z * 200);
}

// The colliders the game hits with are far larger than what is seen, so the model counts. Its shape cannot be read,
// only the box around it: at the far end that is taken for the head of an axe or the thick end of a club, and a
// thin bar through the hand for the handle. Other pieces of some size are boxes of their own. Called again and again,
// because a model can arrive in pieces. False while there is none.
bool Held::measure(Object* bone) {
    constexpr float kHead = 0.35f;     // of the length
    constexpr float kSmallest = 0.03f; // half a length
    struct Model {
        Object* transform;
        Vec3 center, half; // metres, in its axes
        float most;
    };
    std::vector<Model> models;
    auto* filters = api.GameObject_GetComponentsInChildren(api.Component_get_gameObject(bone), api.MeshFilter, false);
    for (int i = 0; filters != nullptr && i < il2cpp::arrayLength(filters); ++i) {
        Object* filter = il2cpp::arrayItem(filters, i);
        Object* mesh = isAlive(filter) ? api.MeshFilter_get_sharedMesh(filter) : nullptr;
        Object* renderer = isAlive(mesh) ? api.Component_GetComponent(filter, api.Renderer) : nullptr;
        if (!isAlive(renderer) || !api.Renderer_get_enabled(renderer)) {
            continue;
        }
        Object* transform = api.Component_get_transform(filter);
        if (reload::apart(transform)) {
            continue;
        }
        const unity::Bounds bounds = api.Mesh_get_bounds(mesh);
        const Vec3 scale = api.Transform_get_lossyScale(transform);
        const Vec3 half = positive(scaled(bounds.extents, scale));
        models.push_back({transform, scaled(bounds.center, scale), half, std::max({half.x, half.y, half.z})});
    }
    std::sort(models.begin(), models.end(), [](const Model& a, const Model& b) { return a.most > b.most; });
    // Small ones would only cost time, and some are never still, such as a flame.
    while (models.size() > 1 && models.back().most <= kSmallest) {
        models.pop_back();
    }
    float sum = 0;
    for (const Model& model : models) {
        sum += model.half.x + model.half.y * 2 + model.half.z * 3;
    }
    const bool complete = std::all_of(parts, parts + count, [](const Part& part) { return isAlive(part.transform.get()); });
    if (complete && count > 0 && models.size() == pieces && std::abs(sum - size) < 0.05f * size) {
        return true;
    }
    pieces = models.size();
    size = sum;
    count = 0;
    through = true; // the new shape may be inside of something
    for (size_t i = 0; i < models.size(); ++i) {
        const Model& model = models[i];
        if (i > 0 || side == kCarried) { // a load has no handle
            addPart(model.transform, model.center, model.half, "piece");
            continue;
        }
        const Vec3 grip = (inverse(poseOf(model.transform)) * poseOf(bone) * Pose{kPalm[side], {}}).position;
        const float held[3] = {grip.x, grip.y, grip.z}, middle[3] = {model.center.x, model.center.y, model.center.z};
        const float half[3] = {model.half.x, model.half.y, model.half.z};
        const int axis = model.most == half[0] ? 0 : model.most == half[1] ? 1 : 2;
        float bar[3], thick[3], head[3], wide[3];
        for (int k = 0; k < 3; ++k) {
            thick[k] = k == axis ? half[k] : std::min(half[k], kHandle);
            const float room = half[k] - thick[k];
            bar[k] = std::clamp(held[k], middle[k] - room, middle[k] + room);
            wide[k] = k == axis ? half[k] * kHead : half[k];
            head[k] = k == axis ? middle[k] + (middle[k] > held[k] ? 1.0f : -1.0f) * (half[k] - wide[k]) : middle[k];
        }
        addPart(model.transform, {bar[0], bar[1], bar[2]}, {thick[0], thick[1], thick[2]}, "handle");
        addPart(model.transform, {head[0], head[1], head[2]}, {wide[0], wide[1], wide[2]}, "head");
    }
    return count > 0;
}

// Where the parts are in the hand. The game may move the weapon in it.
void Held::follow(Object* bone) {
    const Pose toHand = inverse(poseOf(bone));
    reach = 0;
    for (int i = 0; i < count; ++i) {
        Part& part = parts[i];
        const Pose at = poseOf(part.transform.get());
        part.inHand = toHand * Pose{at.position + rotate(at.rotation, part.center), at.rotation};
        reach = std::max(reach, length(part.inHand.position) + length(part.half));
    }
}

// What can be seen and is not alive: creatures are hit, not leaned on. The game has more layers with colliders
// nobody sees, for its own purposes.
int solidLayers() {
    static int mask = 0;
    if (mask == 0) {
        for (int i = 0; i < 32; ++i) {
            const std::string name = il2cpp::toUtf8(api.LayerMask_LayerToName(i));
            for (const char* solid : {"Default", "TreeWS", "CullingMedium", "GreebleSmall", "CullingFar", "CullingNone",
                                      "Prop", "BasicCollider", "Terrain", "PickUp", "SmallDynamic"}) {
                mask |= name == solid ? 1 << i : 0;
            }
        }
    }
    return mask;
}

void findObstacles(Vec3 around, float radius, Object* player) {
    g_obstacles.clear();
    auto* list = api.Physics_OverlapSphere(around, radius, solidLayers(), unity::kIgnoreTriggers);
    for (int i = 0; list != nullptr && i < il2cpp::arrayLength(list); ++i) {
        Object* collider = il2cpp::arrayItem(list, i);
        if (!isAlive(collider)) {
            continue;
        }
        Object* transform = api.Component_get_transform(collider);
        if (api.Transform_IsChildOf(transform, api.GameObject_get_transform(player)) ||
            *reinterpret_cast<il2cpp::Class**>(collider) == api.CharacterController) {
            continue;
        }
        Object* body = api.Collider_get_attachedRigidbody(collider);
        const bool loose = isAlive(body) && !api.Rigidbody_get_isKinematic(body);
        g_obstacles.push_back({collider, loose ? body : nullptr, poseOf(transform)});
    }
}

void report(Object* collider, float depth) {
    static std::set<std::string> known;
    const std::string name = il2cpp::toUtf8(api.Object_get_name(collider));
    if (known.size() < 200 && known.insert(name).second) {
        const int layer = api.GameObject_get_layer(api.Component_get_gameObject(collider));
        LOG_INFO("Held item touches '%s' (%s), layer %d %s, %.1f cm deep", name.c_str(), il2cpp::className(collider).c_str(),
                 layer, il2cpp::toUtf8(api.LayerMask_LayerToName(layer)).c_str(), depth * 100);
    }
}

bool overlap(const Part& part, const Pose& box, const Obstacle& obstacle, Vec3& way, float& depth) {
    return api.Physics_ComputePenetration(part.probeCollider.get(), &box.position, &box.rotation, obstacle.collider,
                                          &obstacle.pose.position, &obstacle.pose.rotation, &way, &depth);
}

// Moves the hand until the item is out of everything. `from` is where it was before this step. False when there is
// no room.
bool Held::moveOut(Pose& at, const Pose& from, float dt) {
    constexpr int kTries = 5;
    for (int attempt = 0; attempt < kTries; ++attempt) {
        bool free = true;
        for (int i = 0; i < count; ++i) {
            for (const Obstacle& obstacle : g_obstacles) {
                const Pose box = at * parts[i].inHand;
                Vec3 way;
                float depth = 0;
                if (!overlap(parts[i], box, obstacle, way, depth) || depth <= skin + kRounding) {
                    continue;
                }
                report(obstacle.collider, depth);
                touching = i;
                touchWay = way;
                if (obstacle.body != nullptr) {
                    if (attempt == 0) { // gives way
                        const float speed = std::min((depth - skin) / std::max(dt, 0.005f), 2.0f);
                        const float mass = std::min(api.Rigidbody_get_mass(obstacle.body), 5.0f);
                        api.Rigidbody_AddForceAtPosition(obstacle.body, way * (-0.3f * speed * mass), box.position, kImpulse);
                    }
                    continue;
                }
                // The shortest way out of something thin, such as a lid, can be on its far side. The item goes back to
                // the side it was on, or stays where it was.
                const Pose before = from * parts[i].inHand;
                const float onward = dot(box.position - before.position, way);
                Vec3 wayBefore;
                float depthBefore = 0;
                const bool touched = overlap(parts[i], before, obstacle, wayBefore, depthBefore);
                const bool farSide = touched ? dot(wayBefore, way) < 0 : onward > 1e-4f;
                if (!farSide) {
                    at.position = at.position + way * (depth - skin);
                } else if (onward > 1e-4f) {
                    at.position = at.position - way * onward;
                } else {
                    return false;
                }
                free = false;
            }
        }
        if (free) {
            return true;
        }
    }
    return false;
}

// How far the item is inside of what does not give way.
float Held::deepest(const Pose& at) const {
    float most = 0;
    for (int i = 0; i < count; ++i) {
        for (const Obstacle& obstacle : g_obstacles) {
            Vec3 way;
            float depth = 0;
            if (obstacle.body == nullptr && overlap(parts[i], at * parts[i].inHand, obstacle, way, depth)) {
                most = std::max(most, depth);
            }
        }
    }
    return most;
}

Quat between(Quat a, Quat b, float t) {
    const float sign = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -1.0f : 1.0f;
    Quat q{a.x + (b.x * sign - a.x) * t, a.y + (b.y * sign - a.y) * t, a.z + (b.z * sign - a.z) * t,
           a.w + (b.w * sign - a.w) * t};
    const float size = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return size > 1e-6f ? Quat{q.x / size, q.y / size, q.z / size, q.w / size} : b;
}

// A knock when the item meets something, by how fast it came, and light ticks while it is drawn along. Resting against
// something is not felt.
void Held::feel(const Pose& wanted, const Pose& before, float dt) {
    constexpr double kApartMs = 150;
    constexpr float kSlowest = 0.15f, kFastest = 3.0f; // metres per second
    constexpr float kTick = 0.03f;
    if (touching < 0) {
        slid = 0;
        return;
    }
    const double now = nowMs();
    const auto pulse = [&](float strength, float ms) {
        haptics::pulse(side == 0 ? 0 : 1, strength, ms);
        if (side == kCarried || (side == 1 && two_hands::holding())) {
            haptics::pulse(0, strength, ms);
        }
    };
    const bool met = now - std::exchange(touchedAt, now) > kApartMs;
    const Pose& part = parts[touching].inHand;
    if (met) {
        const Vec3 moved = (wanted * part).position - (asked * part).position;
        const float speed = -dot(moved, touchWay) / std::max(dt, 0.005f);
        if (speed > kSlowest) {
            const float hard = std::min(speed / kFastest, 1.0f);
            pulse(0.2f + 0.6f * hard, 20 + 40 * hard);
        }
        slid = 0;
        return;
    }
    slid += length((hand * part).position - (before * part).position);
    if (slid > kTick) {
        slid = 0;
        pulse(0.12f, 15);
    }
}

Pose Held::hold(const Pose& wanted, Object* bone, Object* player, const Object* now) {
    if (now == nullptr || !isAlive(bone) || !isAlive(player)) {
        solid::letGo(side);
        return wanted;
    }
    bool gone = false;
    for (int i = 0; i < count; ++i) {
        gone |= !isAlive(parts[i].transform.get()) || !isAlive(parts[i].probeCollider.get());
    }
    constexpr double kLookMs = 500;
    const double time = nowMs();
    if (now != item) {
        item = now;
        count = 0;
        valid = false;
        tried = 0;
    }
    if (gone) {
        count = 0;
    }
    if (time - tried > (count == 0 ? kLookMs / 4 : kLookMs)) {
        tried = time;
        measure(bone);
    }
    if (count == 0) {
        return wanted;
    }
    follow(bone);
    if (!g_config.solidWeapons) {
        valid = false;
        return wanted;
    }
    const float dt = static_cast<float>(std::min(time - last, 100.0) * 0.001);
    last = time;
    const float allowed = side == 1 && hands::striking() ? kBite : kSkin; // blades are in the right hand
    skin = allowed > skin ? allowed : std::max(allowed, skin - kSkinSpeed * dt);

    if (!valid || length(wanted.position - hand.position) > kTooFar) {
        if (valid && !through) {
            LOG_INFO("%s: goes through, too far from the controller", kNames[side]);
        }
        valid = through = true;
        hand = wanted;
    }
    findObstacles((wanted.position + hand.position) * 0.5f, length(wanted.position - hand.position) * 0.5f + reach,
                  player);
    if (through) {
        // Inside of something, by force or because it was taken out there. Solid again once it is free.
        hand = wanted;
        Pose out = wanted;
        moveOut(out, out, dt);
        asked = wanted;
        through = length(out.position - wanted.position) > 1e-4f;
        return wanted;
    }

    // In small steps, so that nothing is jumped over, and moved out of what is in the way after each: that makes
    // it slide.
    const Pose before = hand;
    touching = -1;
    const Quat turn = wanted.rotation * conjugate(hand.rotation);
    const float angle = 2 * std::acos(std::min(1.0f, std::abs(turn.w)));
    const float travel = length(wanted.position - hand.position) + angle * reach;
    const int steps = std::clamp(static_cast<int>(std::ceil(travel / kStep)), 1, kMaxSteps);
    const float longest = 1.5f * std::max(kStep, travel / static_cast<float>(steps));
    for (int i = 0; i < steps; ++i) {
        const float part = 1.0f / static_cast<float>(steps - i);
        Pose next{hand.position + (wanted.position - hand.position) * part,
                  between(hand.rotation, wanted.rotation, part)};
        // Moving out never takes much more than the step itself: more would be a jump to the other side.
        if (!moveOut(next, hand, dt) || length(next.position - hand.position) > longest) {
            // Something came to be right across the item, such as a door: held there, it would never come free.
            through = deepest(hand) > skin + kStuck;
            break;
        }
        hand = next;
        if (g_obstacles.empty()) {
            hand = wanted;
            break;
        }
    }
    feel(wanted, before, dt);
    asked = wanted;
    return hand;
}

} // namespace

bool shaft(Shaft& shaft) {
    const Held& held = g_held[1];
    if (held.item == nullptr || held.count == 0) {
        return false;
    }
    const Part& handle = held.parts[0]; // always the first
    const Vec3 half = handle.half;
    const Vec3 axis = half.x >= half.y && half.x >= half.z ? Vec3{half.x, 0, 0}
                      : half.y >= half.z                   ? Vec3{0, half.y, 0}
                                                           : Vec3{0, 0, half.z};
    const Vec3 way = rotate(handle.inHand.rotation, axis);
    shaft = {handle.inHand.position - way, handle.inHand.position + way};
    if (length(shaft.butt) > length(shaft.head)) {
        std::swap(shaft.butt, shaft.head);
    }
    return true;
}

void letGo(int side) {
    g_held[side].valid = false;
    g_held[side].item = nullptr;
}

Pose hold(int side, const Pose& wanted, Object* bone, Object* player) {
    // Not the bag, the notebook or the backpack: those are looked at, not swung around.
    const Object* now = !hands::inVehicle() && gameplay::playing() ? hands::itemIn(side) : nullptr;
    return g_held[side].hold(wanted, bone, player, now);
}

Pose carry(const Pose& wanted, Object* root, Object* player) {
    return g_held[kCarried].hold(wanted, root, player, root);
}

} // namespace sonsvr::solid
