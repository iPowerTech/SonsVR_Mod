#include "cheats.h"

#include "config.h"
#include "hook.h"
#include "log.h"
#include "unity.h"

#include <algorithm>

namespace sonsvr::cheats {

namespace {

using il2cpp::MethodInfo;
using il2cpp::Object;
using il2cpp::Ref;
using unity::api;
using unity::isAlive;

// The game takes from these values in many places, some of them inside its own classes. So the lowest height each may
// have is remembered, and whatever was taken since the last frame is given back.
struct Kept {
    const char* name;
    const bool* on;
    const unity::Method<Object*(Object*)>* stat;
    bool known = false;
    float lowest = 0;
};
Kept g_kept[] = {
    {"health", &g_config.infiniteHealth, &api.Vitals_get_Health},
    {"stamina", &g_config.infiniteStamina, &api.Vitals_get_Stamina},
    {"hunger", &g_config.infiniteHunger, &api.Vitals_get_Fullness},
    {"thirst", &g_config.infiniteThirst, &api.Vitals_get_Hydration},
    {"sleep", &g_config.infiniteSleep, &api.Vitals_get_Rested},
};
Ref g_vitals;
bool g_loading = false;   // a saved game sets the values it had
bool g_reloading = false; // rounds are moving from the backpack to the gun

void forget() {
    for (Kept& kept : g_kept) {
        kept.known = false;
    }
}

// Damage has to be stopped before it is applied: the game looks for death right after it.
void (*g_originalApplyDamage)(Object*, float, const MethodInfo*) = nullptr;
void hookedApplyDamage(Object* vitals, float amount, const MethodInfo* method) {
    if (!g_config.infiniteHealth) {
        g_originalApplyDamage(vitals, amount, method);
    }
}

// Drowning sets the health instead of applying damage.
void (*g_originalSetHealth)(Object*, float, const MethodInfo*) = nullptr;
void hookedSetHealth(Object* vitals, float value, const MethodInfo* method) {
    if (g_config.infiniteHealth && !g_loading) {
        if (Object* health = api.Vitals_get_Health(vitals)) {
            value = std::max(value, unity::field<float>(health, api.stat_current));
        }
    }
    g_originalSetHealth(vitals, value, method);
}

void (*g_originalLoad)(Object*, Object*, const MethodInfo*) = nullptr;
void hookedLoad(Object* vitals, Object* state, const MethodInfo* method) {
    g_loading = true;
    g_originalLoad(vitals, state, method);
    g_loading = false;
    forget();
}

void (*g_originalAmmoSpent)(Object*, const MethodInfo*) = nullptr;
void hookedAmmoSpent(Object* controller, const MethodInfo* method) {
    if (!g_config.infiniteAmmo) {
        g_originalAmmoSpent(controller, method);
    }
}

void (*g_originalArrowSpent)(Object*, const MethodInfo*) = nullptr;
void hookedArrowSpent(Object* controller, const MethodInfo* method) {
    if (!g_config.infiniteAmmo) {
        g_originalArrowSpent(controller, method);
    }
}

void (*g_originalReload)(Object*, Object*, bool, const MethodInfo*) = nullptr;
void hookedReload(Object* controller, Object* weapon, bool single, const MethodInfo* method) {
    g_reloading = g_config.infiniteAmmo;
    g_originalReload(controller, weapon, single, method);
    g_reloading = false;
}

bool (*g_originalRemoveItem)(Object*, int, int, bool, bool, bool, Object*, bool, const MethodInfo*) = nullptr;
bool hookedRemoveItem(Object* inventory, int item, int amount, bool overflow, bool equipPrevious, bool fromQuickSelect,
                      Object* instance, bool instantDestroy, const MethodInfo* method) {
    return g_reloading || g_originalRemoveItem(inventory, item, amount, overflow, equipPrevious, fromQuickSelect,
                                               instance, instantDestroy, method);
}

} // namespace

bool install() {
    return hook("Vitals.ApplyDamage", api.Vitals_ApplyDamage.address(), &hookedApplyDamage, &g_originalApplyDamage) &&
           hook("Vitals.SetHealth", api.Vitals_SetHealth.address(), &hookedSetHealth, &g_originalSetHealth) &&
           hook("Vitals.LoadVitalsFromPlayerData", api.Vitals_LoadVitalsFromPlayerData.address(), &hookedLoad,
                &g_originalLoad) &&
           hook("RangedWeaponController.OnAmmoSpent", api.RangedWeaponController_OnAmmoSpent.address(),
                &hookedAmmoSpent, &g_originalAmmoSpent) &&
           hook("BowWeaponController.OnAmmoSpent", api.BowWeaponController_OnAmmoSpent.address(), &hookedArrowSpent,
                &g_originalArrowSpent) &&
           hook("RangedWeaponController.ReloadAmmo", api.RangedWeaponController_ReloadAmmo.address(), &hookedReload,
                &g_originalReload) &&
           hook("PlayerInventory.RemoveItem", api.PlayerInventory_RemoveItem.address(), &hookedRemoveItem,
                &g_originalRemoveItem);
}

void update() {
    if (std::none_of(std::begin(g_kept), std::end(g_kept), [](const Kept& kept) { return *kept.on || kept.known; })) {
        return;
    }
    Object* vitals = api.LocalPlayer_get_Vitals();
    if (!isAlive(vitals)) {
        forget();
        return;
    }
    if (vitals != g_vitals.get()) {
        g_vitals.set(vitals);
        forget();
    }
    for (Kept& kept : g_kept) {
        Object* stat = *kept.on ? (*kept.stat)(vitals) : nullptr;
        if (stat == nullptr) {
            kept.known = false;
            continue;
        }
        float& current = unity::field<float>(stat, api.stat_current);
        if (!kept.known) {
            kept.known = true;
            kept.lowest = current;
            LOG_INFO("Cheat: %s stays at %.1f or more", kept.name, current);
        }
        current = kept.lowest = std::max(current, kept.lowest);
    }
}

} // namespace sonsvr::cheats
