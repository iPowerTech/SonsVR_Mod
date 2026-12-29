#include "hands.h"

#include "clock.h"
#include "haptics.h"
#include "hook.h"
#include "log.h"
#include "reach.h"
#include "two_hands.h"

#include <iterator>
#include <string>

namespace sonsvr::hands {

namespace {

using il2cpp::MethodInfo;
using il2cpp::Object;
using il2cpp::String;
using unity::api;
using unity::isAlive;

constexpr double kFreshMs = 150; // a prompt that has not been updated for this long is gone

enum class Kind { Tap, Hold, Own, Attack };
struct Prompt {
    const char* action;
    Kind kind;
    double seen = -1e9;
};
// Everything that is on the south button of the gamepad, and what a blade does with the attack button besides
// hitting, such as splitting a log.
Prompt g_prompts[] = {
    {"Take", Kind::Tap},           {"Interact", Kind::Tap},     {"Use", Kind::Hold},   {"Open", Kind::Hold},
    {"ShoulderTap", Kind::Hold},   {"Sleep", Kind::Own},        {"RevivePlayer", Kind::Own},
    {"ResetTrap", Kind::Own},      {"ConfirmModal", Kind::Own}, {"Confirm", Kind::Own}, {"Select", Kind::Own},
    {"AddIngredient", Kind::Own},  {"Boost", Kind::Own},
    {"PrimaryAction", Kind::Attack}, {"PlaceElement", Kind::Attack}, {"CutElement", Kind::Attack},
};

using UpdateFunction = void(Object*, const MethodInfo*);
UpdateFunction* g_originalUpdate = nullptr;

// Runs for every button shown on screen, once in every frame.
void hookedUpdate(Object* self, const MethodInfo* method) {
    g_originalUpdate(self, method);
    if (const String* action = unity::field<String*>(self, api.inputIcon_action)) {
        const std::string name = il2cpp::toUtf8(action);
        for (Prompt& prompt : g_prompts) {
            if (name == prompt.action) {
                prompt.seen = nowMs();
                break;
            }
        }
    }
}

constexpr double kAttackMs = 1500; // how long an animation of the game goes on after the button
double g_attackAsked = -1e9;
UpdateFunction* g_originalEnableWeapon = nullptr;

struct Controller {
    Object* object = nullptr; // only valid while fresh
    double seen = -1e9;
    bool spear = false, tool = false, stick = false;
    SecondHand second = SecondHand::None;
} g_controller;
UpdateFunction* g_originalMeleeUpdate = nullptr;

bool g_open = false;
double g_firstContact = 0; // of this opening, 0 before
using ContactFunction = void(Object*, Object*, const MethodInfo*);
ContactFunction* g_originalContact = nullptr;

void hookedEnableWeapon(Object* self, const MethodInfo* method) {
    if (!blade() || nowMs() - g_attackAsked < kAttackMs) {
        g_originalEnableWeapon(self, method);
    }
}

// The first contacts reported after opening are with everything the blade was already touching. Pulling it out of
// a tree is not a blow.
void hookedContact(Object* self, Object* other, const MethodInfo* method) {
    constexpr double kSameStepMs = 2;
    if (g_open && blade() && self == unity::field<Object*>(g_controller.object, api.melee_weaponInfo)) {
        if (g_firstContact == 0) {
            g_firstContact = nowMs();
        }
        if (nowMs() - g_firstContact < kSameStepMs) {
            return;
        }
    }
    g_originalContact(self, other, method);
}

// The game makes one of these sounds for every blow that counted, whatever it met. Its characters have such weapons too.
void feelBlow(Object* self, float strength, float ms) {
    if (nowMs() - g_controller.seen < kFreshMs && self == unity::field<Object*>(g_controller.object, api.melee_weaponInfo)) {
        haptics::pulse(1, strength, ms);
        if (two_hands::holding()) {
            haptics::pulse(0, strength * 0.8f, ms);
        }
    }
}

void (*g_originalSurfaceSound)(Object*, il2cpp::String*, const MethodInfo*) = nullptr;
void hookedSurfaceSound(Object* self, il2cpp::String* path, const MethodInfo* method) {
    feelBlow(self, 0.9f, 70);
    g_originalSurfaceSound(self, path, method);
}

void (*g_originalArmourSound)(Object*, Object*, const MethodInfo*) = nullptr;
void hookedArmourSound(Object* self, Object* node, const MethodInfo* method) {
    feelBlow(self, 1.0f, 60);
    g_originalArmourSound(self, node, method);
}

void (*g_originalFleshSound)(Object*, const MethodInfo*) = nullptr;
void hookedFleshSound(Object* self, const MethodInfo* method) {
    feelBlow(self, 0.7f, 90);
    g_originalFleshSound(self, method);
}

// Items of the right hand; null when it is empty.
Object* rightHandItem() {
    Object* inventory = api.LocalPlayer_get_Inventory();
    return isAlive(inventory) ? api.PlayerInventory_get_RightHandItem(inventory) : nullptr;
}

bool isWeapon(Object* item) {
    Object* data = item != nullptr ? api.ItemInstance_get_Data(item) : nullptr;
    return data != nullptr && (unity::field<int>(data, api.itemData_type) & api.itemTypes_weapons) != 0;
}

il2cpp::Ref g_equipped; // the last item that came to a hand
double g_equippedAt = -1e9;
bool (*g_originalTryEquip)(Object*, Object*, bool, bool, uint64_t, bool, bool, const MethodInfo*) = nullptr;
bool hookedTryEquip(Object* self, Object* item, bool fromWorld, bool memorize, uint64_t slot, bool skipObject,
                    bool firstLook, const MethodInfo* method) {
    const bool taken = g_originalTryEquip(self, item, fromWorld, memorize, slot, skipObject, firstLook, method);
    if (taken && item != nullptr && self == api.LocalPlayer_get_Inventory()) {
        g_equipped.set(item);
        g_equippedAt = nowMs();
    }
    return taken;
}

// The game tosses things away in front of the body.
bool g_dropping = false;
Vec3 g_dropSpeed;
void (*g_originalDropItem)(int, Object*, bool, Object**, int, const MethodInfo*) = nullptr;
void hookedDropItem(int id, Object* item, bool fake, Object** result, int count, const MethodInfo* method) {
    g_originalDropItem(id, item, fake, result, count, method);
    if (g_dropping && result != nullptr && isAlive(*result)) {
        if (Object* body = api.GameObject_GetComponentInChildren(*result, api.Rigidbody, true); isAlive(body)) {
            api.Rigidbody_Sleep(body); // forgets the push of the game
            api.Rigidbody_set_velocity(body, g_dropSpeed);
        }
    }
}

void (*g_originalDropPlace)(int, Object*, bool, Vec3*, Quat*, Vec3*, const MethodInfo*) = nullptr;
void hookedDropPlace(int id, Object* item, bool fake, Vec3* position, Quat* rotation, Vec3* velocity,
                     const MethodInfo* method) {
    g_originalDropPlace(id, item, fake, position, rotation, velocity, method);
    if (g_dropping) {
        reach::palm(1, *position);
    }
}

// Runs in every frame for the melee weapon in use.
void hookedMeleeUpdate(Object* self, const MethodInfo* method) {
    if (self != g_controller.object || nowMs() - g_controller.seen > kFreshMs) {
        Object* item = rightHandItem();
        Object* data = item != nullptr ? api.ItemInstance_get_Data(item) : nullptr;
        const std::string name = isAlive(data) ? il2cpp::toUtf8(api.Object_get_name(data)) : "";
        const std::string kind = il2cpp::className(self);
        const auto has = [&](const char* word) {
            return name.find(word) != std::string::npos || kind.find(word) != std::string::npos;
        };
        g_controller.object = self;
        g_controller.spear = has("Spear");
        g_controller.stick = kind == "StickWeaponController";
        g_controller.tool = has("Chainsaw") || has("ChainSaw") || has("Shovel") || has("Pickaxe") || has("PickAxe");
        // The game works the chainsaw with both hands itself.
        g_controller.second = has("Chainsaw") || has("ChainSaw") || has("Knife") || has("Machete") || has("Baton")
                                  ? SecondHand::None
                              : has("Katana") ? SecondHand::Behind
                                              : SecondHand::Anywhere;
        LOG_INFO("Melee weapon: %s (%s)%s", name.c_str(), kind.c_str(), g_controller.tool ? ", worked by the game" : "");
    }
    g_controller.seen = nowMs();
    g_originalMeleeUpdate(self, method);
}

} // namespace

bool install() {
    return hook("DynamicInputIcon.Update", api.DynamicInputIcon_Update.address(), &hookedUpdate, &g_originalUpdate) &&
           hook("animEventsManager.enableWeapon", api.AnimEventsManager_enableWeapon.address(), &hookedEnableWeapon,
                &g_originalEnableWeapon) &&
           hook("MeleeWeaponController.Update", api.MeleeWeaponController_Update.address(), &hookedMeleeUpdate,
                &g_originalMeleeUpdate) &&
           hook("PlayerInventory.TryEquip", api.PlayerInventory_TryEquip.address(), &hookedTryEquip,
                &g_originalTryEquip) &&
           hook("PlayerInventory.DropItemInternal", api.PlayerInventory_DropItemInternal.address(), &hookedDropItem,
                &g_originalDropItem) &&
           hook("ItemUtils.CalculateDropPositionAndRotation", api.ItemUtils_CalculateDropPositionAndRotation.address(),
                &hookedDropPlace, &g_originalDropPlace) &&
           hook("weaponInfo.OnTriggerEnter", api.WeaponInfo_OnTriggerEnter.address(), &hookedContact,
                &g_originalContact) &&
           hook("weaponInfo.PlaySurfaceHitAudio", api.WeaponInfo_PlaySurfaceHitAudio.address(), &hookedSurfaceSound,
                &g_originalSurfaceSound) &&
           hook("weaponInfo.PlayArmourHitAudio", api.WeaponInfo_PlayArmourHitAudio.address(), &hookedArmourSound,
                &g_originalArmourSound) &&
           hook("weaponInfo.PlayHitFleshAudio", api.WeaponInfo_PlayHitFleshAudio.address(), &hookedFleshSound,
                &g_originalFleshSound);
}

Offer offered() {
    Offer offer;
    const double now = nowMs();
    for (const Prompt& prompt : g_prompts) {
        if (now - prompt.seen < kFreshMs) {
            offer.tap |= prompt.kind == Kind::Tap;
            offer.hold |= prompt.kind == Kind::Hold;
            offer.own |= prompt.kind == Kind::Own;
            offer.attack |= prompt.kind == Kind::Attack;
        }
    }
    return offer;
}

bool weapon() {
    return isWeapon(rightHandItem());
}

bool blade() {
    return nowMs() - g_controller.seen < kFreshMs && !g_controller.tool;
}

bool spear() {
    return blade() && g_controller.spear;
}

bool stick() {
    return blade() && g_controller.stick;
}

bool tool() {
    return nowMs() - g_controller.seen < kFreshMs && g_controller.tool;
}

Object* meleeController() {
    return nowMs() - g_controller.seen < kFreshMs ? g_controller.object : nullptr;
}

SecondHand secondHand() {
    return nowMs() - g_controller.seen < kFreshMs ? g_controller.second : SecondHand::None;
}

void attackAsked() {
    g_attackAsked = nowMs();
}

void strike(bool on) {
    static il2cpp::Ref events;
    if (!isAlive(events.get())) {
        Object* player = api.LocalPlayer_get_GameObject();
        events.set(isAlive(player) ? api.GameObject_GetComponentInChildren(player, api.AnimEventsManager, true) : nullptr);
    }
    g_open = on && isAlive(events.get());
    g_firstContact = 0;
    if (!isAlive(events.get())) {
        return;
    }
    if (on) {
        // What the animation would have done as well: the sound, and what a blow costs.
        g_originalEnableWeapon(events.get(), api.AnimEventsManager_enableWeapon.info);
        api.AnimEventsManager_MeleeSwingAudio(events.get());
        if (blade()) {
            constexpr int kNormalAttack = 0;
            api.MeleeWeaponController_OnSwingWeapon(g_controller.object, kNormalAttack);
        }
    } else {
        api.AnimEventsManager_disableWeapon(events.get());
    }
}

bool striking() {
    return g_open;
}

const Object* itemIn(int hand) {
    if (hand == 1) {
        return rightHandItem();
    }
    Object* inventory = api.LocalPlayer_get_Inventory();
    return isAlive(inventory) ? api.PlayerInventory_get_LeftHandItem(inventory) : nullptr;
}

bool inVehicle() {
    return api.LocalPlayer_get_IsInGolfCart();
}

Load carried() {
    Load load;
    Object* inventory = api.LocalPlayer_get_Inventory();
    if (!isAlive(inventory)) {
        return load;
    }
    Object* bulky = api.PlayerInventory_get_HeldOnlyItemController(inventory);
    if (isAlive(bulky)) {
        load.amount = api.HeldOnlyItemController_get_Amount(bulky);
    }
    Object* body = api.LocalPlayer_get_CarryBody();
    load.body = isAlive(body) && api.CarryBody_IsCarryingBody(body);
    return load;
}

bool holdsNew(double since, const Object* before) {
    return g_equippedAt >= since && g_equipped.get() != nullptr && g_equipped.get() == rightHandItem() &&
           kindHeld() != before;
}

const Object* kindHeld() {
    Object* item = rightHandItem();
    return item != nullptr ? api.ItemInstance_get_Data(item) : nullptr;
}

bool canStore() {
    Object* item = rightHandItem();
    Object* data = item != nullptr ? api.ItemInstance_get_Data(item) : nullptr;
    return data != nullptr && !unity::field<bool>(data, api.itemData_canNotBeStored) &&
           !unity::field<bool>(data, api.itemData_alwaysDropOnUnequip);
}

bool axe() {
    Object* item = rightHandItem();
    Object* data = item != nullptr ? api.ItemInstance_get_Data(item) : nullptr;
    return data != nullptr && (unity::field<int>(data, api.itemData_type) & api.itemTypes_axe) != 0;
}

bool canDrop() {
    Object* item = rightHandItem();
    Object* data = item != nullptr ? api.ItemInstance_get_Data(item) : nullptr;
    // The game would lose one without a model for the ground.
    return data != nullptr && (unity::field<int>(data, api.itemData_type) & api.itemTypes_droppable) != 0 &&
           isAlive(unity::field<Object*>(data, api.itemData_pickupPrefab));
}

bool busy() {
    return api.LocalPlayer_get_IsInMidAction();
}

void drop(Vec3 speed) {
    Object* inventory = api.LocalPlayer_get_Inventory();
    if (!isAlive(inventory)) {
        return;
    }
    g_dropping = true;
    g_dropSpeed = speed;
    api.PlayerInventory_DropRightHandItem(inventory, true); // and takes out again what was held before
    g_dropping = false;
}

} // namespace sonsvr::hands
