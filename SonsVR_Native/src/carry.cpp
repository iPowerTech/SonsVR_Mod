#include "carry.h"

#include "clock.h"
#include "gameplay.h"
#include "hands.h"
#include "log.h"
#include "solid.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace sonsvr::carry {

namespace {

using il2cpp::Object;
using il2cpp::Ref;
using unity::api;
using unity::isAlive;

constexpr double kTurnMs = 250;     // from the right hand to both, and back
constexpr double kLookMs = 300;     // pieces come and go with animations
constexpr float kPalm = 0.025f;     // from the middle of the hand to its skin
constexpr float kNear = 0.10f, kApart = 0.25f; // metres between the hands: closer they do not tell a direction
constexpr float kPastEnd = 0.15f;   // a hand further out than this does not carry
constexpr float kLean = 1.2f;       // radians, of a pile towards the chest: onto the forearms, out of the view
constexpr float kLeanLong = 1.5f;   // of one with four large stones, which would reach the face
constexpr float kLong = 0.35f;      // metres from the first piece to the middle of the others
constexpr float kBody = 0.10f;      // in front of the eyes: the near side of the load is no closer

// The load, seen from the object of the game that all of it hangs on.
struct Load {
    Ref root;
    int id = 0, amount = 0;
    double looked = -1e9;
    bool known = false;
    Vec3 along, up;  // from the left hand to the right one, and against gravity
    Vec3 support;    // the middle of the lower side
    float length = 0;
    float deep = 0;  // half, towards the chest
} g_load;

float g_weight = 0;
double g_last = 0;
Pose g_wanted;
bool g_both = false;

bool g_moved = false;
Vec3 g_restAt;
Quat g_restTurn;

Pose poseOf(Object* transform) {
    return {api.Transform_get_position(transform), api.Transform_get_rotation(transform)};
}

// The object that carries all pieces of this kind, null while nothing is carried.
Object* find(int& id, int& amount) {
    Object* inventory = api.LocalPlayer_get_Inventory();
    Object* controller = isAlive(inventory) ? api.PlayerInventory_get_HeldOnlyItemController(inventory) : nullptr;
    amount = isAlive(controller) ? api.HeldOnlyItemController_get_Amount(controller) : 0;
    if (amount <= 0) {
        return nullptr;
    }
    id = unity::field<int>(controller, api.heldOnly_itemId);
    auto* kinds = unity::field<il2cpp::Array*>(controller, api.heldOnly_items);
    for (int i = 0; kinds != nullptr && i < il2cpp::arrayLength(kinds); ++i) {
        Object* kind = il2cpp::arrayItem(kinds, i);
        if (kind == nullptr || unity::field<int>(kind, api.heldOnlyKind_itemId) != id) {
            continue;
        }
        auto* pieces = unity::field<il2cpp::Array*>(kind, api.heldOnlyKind_held);
        Object* first = pieces != nullptr && il2cpp::arrayLength(pieces) > 0 ? il2cpp::arrayItem(pieces, 0) : nullptr;
        if (!isAlive(first)) {
            return nullptr;
        }
        for (Object* t = api.GameObject_get_transform(first); isAlive(t); t = api.Transform_get_parent(t)) {
            if (il2cpp::toUtf8(api.Object_get_name(t)) == "HeldOnlyItemsParent") {
                return t;
            }
        }
        return nullptr;
    }
    return nullptr;
}

void measure(Object* root) {
    struct Piece {
        Vec3 center, axes[3]; // half lengths
    };
    std::vector<Piece> pieces;
    const Pose toRoot = inverse(poseOf(root));
    auto* filters = api.GameObject_GetComponentsInChildren(api.Component_get_gameObject(root), api.MeshFilter, false);
    for (int i = 0; filters != nullptr && i < il2cpp::arrayLength(filters); ++i) {
        Object* filter = il2cpp::arrayItem(filters, i);
        Object* mesh = isAlive(filter) ? api.MeshFilter_get_sharedMesh(filter) : nullptr;
        Object* renderer = isAlive(mesh) ? api.Component_GetComponent(filter, api.Renderer) : nullptr;
        if (!isAlive(renderer) || !api.Renderer_get_enabled(renderer)) {
            continue;
        }
        Object* transform = api.Component_get_transform(filter);
        const Pose at = toRoot * poseOf(transform);
        const Vec3 scale = api.Transform_get_lossyScale(transform);
        const unity::Bounds box = api.Mesh_get_bounds(mesh);
        const Vec3 half{std::abs(box.extents.x * scale.x), std::abs(box.extents.y * scale.y), std::abs(box.extents.z * scale.z)};
        Piece piece;
        piece.center = (at * Pose{{box.center.x * scale.x, box.center.y * scale.y, box.center.z * scale.z}, {}}).position;
        piece.axes[0] = rotate(at.rotation, {half.x, 0, 0});
        piece.axes[1] = rotate(at.rotation, {0, half.y, 0});
        piece.axes[2] = rotate(at.rotation, {0, 0, half.z});
        std::sort(piece.axes, piece.axes + 3, [](Vec3 a, Vec3 b) { return length(a) > length(b); });
        pieces.push_back(piece);
    }
    g_load.known = !pieces.empty();
    if (!g_load.known) {
        return;
    }
    const Piece& first = pieces.front();
    const Vec3 along = normalized(first.axes[0]);
    Vec3 others;
    for (const Piece& piece : pieces) {
        others = others + (piece.center - first.center);
    }
    others = others - along * dot(others, along);
    // One alone lies on its flat side, the others beside the first one.
    Vec3 up = normalized(first.axes[2]);
    if (length(others) > 0.05f) {
        const Vec3 pile = normalized(others);
        const float lean = length(others) > kLong * static_cast<float>(pieces.size()) ? kLeanLong : kLean;
        up = pile * std::cos(lean) - cross(pile, along) * std::sin(lean);
    }
    const Vec3 across = cross(up, along);
    const Vec3 ways[3] = {along, up, across};
    float low[3], high[3];
    for (int k = 0; k < 3; ++k) {
        low[k] = std::numeric_limits<float>::max();
        high[k] = -low[k];
        for (const Piece& piece : pieces) {
            const float middle = dot(piece.center, ways[k]);
            const float half = std::abs(dot(piece.axes[0], ways[k])) + std::abs(dot(piece.axes[1], ways[k])) +
                               std::abs(dot(piece.axes[2], ways[k]));
            low[k] = std::min(low[k], middle - half);
            high[k] = std::max(high[k], middle + half);
        }
    }
    g_load.along = along;
    g_load.up = up;
    g_load.length = high[0] - low[0];
    g_load.deep = (high[2] - low[2]) * 0.5f;
    g_load.support = along * ((low[0] + high[0]) * 0.5f) + up * low[1] + across * ((low[2] + high[2]) * 0.5f);
}

// With both hands under it.
Pose lying(const aim::Hand (&hands)[2], const Pose& head) {
    const Quat heading = yawOnly(head.rotation);
    const Vec3 between = hands[1].controller - hands[0].controller;
    const float sure = std::clamp((length(between) - kNear) / (kApart - kNear), 0.0f, 1.0f);
    const Vec3 along = normalized(rotate(heading, {1, 0, 0}) * (1 - sure) + normalized(between) * sure);
    const Vec3 back = rotate(heading, {0, 0, -1});
    Vec3 up = std::abs(along.y) < 0.95f ? Vec3{0, 1, 0} : back;
    up = normalized(up - along * dot(up, along));
    const Quat turn = lookRotation(along, up) * conjugate(lookRotation(g_load.along, g_load.up));
    Vec3 middle = (hands[0].controller + hands[1].controller) * 0.5f + up * kPalm;
    // Out of the body and the face, unless it is held up over the head.
    const float nearest = -dot(middle - head.position, back) - g_load.deep * std::abs(dot(cross(up, along), back));
    const float below = std::clamp((head.position.y - middle.y) / 0.2f, 0.0f, 1.0f);
    middle = middle - back * (std::clamp(kBody - nearest, 0.0f, g_load.deep) * below);
    return {middle - rotate(turn, g_load.support), turn};
}

} // namespace

void steady(aim::Hand (&hands)[2], const Pose& head, Object* player) {
    const double now = nowMs();
    const float step = static_cast<float>(std::min(now - g_last, 100.0) / kTurnMs);
    g_last = now;
    int id = 0, amount = 0;
    Object* root = gameplay::playing() && !hands::inVehicle() ? find(id, amount) : nullptr;
    if (root == nullptr) {
        g_load.root.set(nullptr);
        g_load.known = false;
        g_weight = 0;
        g_both = false;
        solid::letGo(solid::kCarried);
        return;
    }
    if (root != g_load.root.get() || id != g_load.id || amount != g_load.amount || now - g_load.looked > kLookMs) {
        g_load.root.set(root);
        g_load.id = id;
        g_load.amount = amount;
        g_load.looked = now;
        measure(root);
    }
    const bool both = g_load.known && hands[0].tracked && hands[1].tracked && hands[0].bone != nullptr &&
                      hands[1].bone != nullptr && hands::itemIn(0) == nullptr &&
                      length(hands[1].controller - hands[0].controller) < g_load.length + 2 * kPastEnd;
    if (both != g_both) {
        g_both = both;
        LOG_INFO("The load lies on %s", both ? "both hands" : "the right hand");
    }
    g_weight = std::clamp(g_weight + (both ? step : -step), 0.0f, 1.0f);
    if (!both) {
        solid::letGo(solid::kCarried);
        return;
    }
    const Pose wanted = lying(hands, head);
    g_wanted = solid::carry(wanted, root, player);
    const Pose moved = g_wanted * inverse(wanted);
    for (aim::Hand& hand : hands) {
        hand.wrist = moved * hand.wrist;
        hand.controller = (moved * Pose{hand.controller, {}}).position;
    }
}

void placed() {
    Object* root = g_load.root.get();
    if (g_weight <= 0 || !g_load.known || !isAlive(root)) {
        return;
    }
    const Pose before = poseOf(root), parent = poseOf(api.Transform_get_parent(root));
    g_restAt = api.Transform_get_localPosition(root);
    g_restTurn = conjugate(parent.rotation) * before.rotation;
    g_moved = true;
    const float t = g_weight * g_weight * (3 - 2 * g_weight);
    api.Transform_set_position(root, before.position + (g_wanted.position - before.position) * t);
    api.Transform_set_rotation(root, blend(before.rotation, g_wanted.rotation, t));
}

void putBack() {
    if (std::exchange(g_moved, false) && isAlive(g_load.root.get())) {
        api.Transform_set_localPosition(g_load.root.get(), g_restAt);
        api.Transform_set_localRotation(g_load.root.get(), g_restTurn);
    }
}

bool holding() {
    return g_both;
}

} // namespace sonsvr::carry
