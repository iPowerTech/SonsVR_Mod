#include "building.h"

#include "carry.h"
#include "clock.h"
#include "config.h"
#include "gameplay.h"
#include "hands.h"
#include "hook.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace sonsvr::building {

namespace {

using il2cpp::MethodInfo;
using il2cpp::Object;
using unity::api;
using unity::isAlive;

constexpr float kSteadyMs = 70;    // evens out the trembling of a hand that points several metres away
constexpr double kFreshMs = 200;

Pose g_ray;
double g_seen = -1e9;
bool g_asking = false; // the game is looking for a place right now
bool g_byHand = false;
double g_placing = -1e9;

// Tells the game, for as long as this exists, that the player stands behind the hand and looks along it. Nothing is
// drawn meanwhile.
class Look {
public:
    Look() {
        const bool byHand = g_config.buildByHand && nowMs() - g_seen < kFreshMs && gameplay::playing();
        if (std::exchange(g_byHand, byHand) != byHand) {
            LOG_INFO("Building follows %s", byHand ? "the hand" : "the view");
        }
        Object* camera = byHand ? api.LocalPlayer_get_MainCam() : nullptr;
        if (!isAlive(camera)) {
            return;
        }
        // The book takes the direction from an object that follows the camera.
        Object* views[] = {api.Component_get_transform(camera), api.ActiveWorldLocation_get_Transform()};
        for (int i = 0; i < 2; ++i) {
            if (isAlive(views[i])) {
                m_views[i] = views[i];
                m_before[i] = {api.Transform_get_position(views[i]), api.Transform_get_rotation(views[i])};
            }
        }
        turn(true);
        g_asking = true;
    }
    ~Look() {
        g_asking = false;
        turn(false);
    }
    Look(const Look&) = delete;
    Look& operator=(const Look&) = delete;

private:
    void turn(bool toHand) {
        for (int i = 0; i < 2; ++i) {
            if (m_views[i] != nullptr && isAlive(m_views[i])) {
                const Pose& to = toHand ? g_ray : m_before[i];
                api.Transform_set_position(m_views[i], to.position);
                api.Transform_set_rotation(m_views[i], to.rotation);
            }
        }
    }

    Object* m_views[2] = {};
    Pose m_before[2];
};

// The eyes of the character, only asked for by the building code.
Vec3 (*g_originalEyes)(const MethodInfo*) = nullptr;
Vec3 hookedEyes(const MethodInfo* method) {
    return g_asking ? g_ray.position : g_originalEyes(method);
}

// Loose pieces, cuts and what is taken apart.
void (*g_originalPieces)(Object*, const MethodInfo*) = nullptr;
void hookedPieces(Object* self, const MethodInfo* method) {
    const Look look;
    g_originalPieces(self, method);
}

// The structures of the book.
void (*g_originalStructures)(Object*, const MethodInfo*) = nullptr;
void hookedStructures(Object* self, const MethodInfo* method) {
    const Look look;
    g_originalStructures(self, method);
    // Walls with several points tell short from long presses themselves.
    if (unity::field<bool>(self, api.structurePlace_active) &&
        unity::field<Object*>(self, api.structurePlace_operation) !=
            unity::field<Object*>(self, api.structurePlace_multiple)) {
        g_placing = nowMs();
    }
}

} // namespace

bool install() {
    return hook("LocalPlayer.GetSteadyCamPos", api.LocalPlayer_GetSteadyCamPos.address(), &hookedEyes,
                &g_originalEyes) &&
           hook("ConstructionManager.LastUpdate", api.ConstructionManager_LastUpdate.address(), &hookedPieces,
                &g_originalPieces) &&
           hook("PlayerStructurePlaceAction.LateUpdate", api.PlayerStructurePlaceAction_LateUpdate.address(),
                &hookedStructures, &g_originalStructures);
}

bool placing() {
    return nowMs() - g_placing < kFreshMs;
}

void placed(const aim::Hand (&hands)[2]) {
    // An axe is swung at what it cuts, so the look has to go on choosing the place.
    if (!hands[1].tracked || hands::axe() || hands::tool()) {
        g_seen = -1e9;
        return;
    }
    Vec3 from = hands[1].controller, along = rotate(hands[1].ray.rotation, {0, 0, 1});
    if (carry::holding()) {
        from = (from + hands[0].controller) * 0.5f;
        along = along + rotate(hands[0].ray.rotation, {0, 0, 1});
    }
    if (length(along) < 0.1f) {
        return; // the hands point at each other
    }
    const Quat turn = lookAlong(normalized(along));
    const double now = nowMs();
    const float passed = static_cast<float>(now - g_seen);
    const float part = passed < kFreshMs ? 1 - std::exp(-passed / kSteadyMs) : 1.0f;
    g_ray = {from, blend(g_ray.rotation, turn, part)};
    g_seen = now;
}

} // namespace sonsvr::building
