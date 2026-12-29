#include "unity.h"

#include "log.h"

namespace sonsvr::unity {

Api api;

namespace {

constexpr int kGraphicsFormatR8G8B8A8Srgb = 4;
constexpr int kHideAndDontSave = 61;

constexpr const char* kCore = "UnityEngine.CoreModule";
constexpr const char* kSrpCore = "Unity.RenderPipelines.Core.Runtime";
constexpr const char* kGame = "Sons";
constexpr const char* kFinalIK = "RootMotion";
constexpr const char* kInput = "Unity.InputSystem";
constexpr const char* kPhysics = "UnityEngine.PhysicsModule";
constexpr const char* kHdrp = "Unity.RenderPipelines.HighDefinition.Runtime";

constexpr const char* kInt = "System.Int32";
constexpr const char* kFloat = "System.Single";
constexpr const char* kBool = "System.Boolean";
constexpr const char* kIntPtr = "System.IntPtr";
constexpr const char* kMat4 = "UnityEngine.Matrix4x4";
constexpr const char* kString = "System.String";
constexpr const char* kType = "System.Type";
constexpr const char* kTransform = "UnityEngine.Transform";
constexpr const char* kVec3 = "UnityEngine.Vector3";
constexpr const char* kQuat = "UnityEngine.Quaternion";
constexpr const char* kVec2 = "UnityEngine.Vector2";
constexpr const char* kCamera = "UnityEngine.Camera";
constexpr const char* kRti = "UnityEngine.Rendering.RenderTargetIdentifier";
constexpr const char* kXRPass = "UnityEngine.Experimental.Rendering.XRPass";
constexpr const char* kXRView = "UnityEngine.Experimental.Rendering.XRView";

template <class Signature>
bool find(Method<Signature>& out, il2cpp::Class* klass, const char* name,
          std::initializer_list<const char*> parameterTypes) {
    out.info = il2cpp::findMethod(klass, name, parameterTypes);
    return out.info != nullptr;
}

bool expectSize(const char* name, il2cpp::Class* klass, size_t expected) {
    const int actual = il2cpp::valueSize(klass);
    if (actual == static_cast<int>(expected)) {
        return true;
    }
    LOG_ERROR("%s is %d bytes in this build, %zu expected", name, actual, expected);
    return false;
}

bool findOffset(int& out, il2cpp::Class* klass, const char* name) {
    out = il2cpp::fieldOffset(klass, name);
    return out >= 0;
}

bool findType(Object*& out, il2cpp::Class* klass) {
    out = il2cpp::typeObject(klass);
    return out != nullptr;
}

// Everything that has to do with the character, its arms and its inventory.
bool resolvePlayer() {
    using il2cpp::findClass;
    auto* object = findClass(kCore, "UnityEngine", "Object");
    auto* component = findClass(kCore, "UnityEngine", "Component");
    auto* transform = findClass(kCore, "UnityEngine", "Transform");
    auto* behaviour = findClass(kCore, "UnityEngine", "Behaviour");
    auto* renderer = findClass(kCore, "UnityEngine", "Renderer");
    auto* physics = findClass(kPhysics, "UnityEngine", "Physics");
    auto* hit = findClass(kPhysics, "UnityEngine", "RaycastHit");
    auto* character = findClass(kGame, "", "FirstPersonCharacter");
    auto* animatorControl = findClass(kGame, "", "PlayerAnimatorControl");
    auto* cursor = findClass(kGame, "Sons.Inventory", "InventoryCursorController");
    auto* biped = findClass(kFinalIK, "RootMotion.FinalIK", "BipedIK");
    auto* solvers = findClass(kFinalIK, "RootMotion.FinalIK", "BipedIKSolvers");
    auto* limb = findClass(kFinalIK, "RootMotion.FinalIK", "IKSolverLimb");
    auto* references = findClass(kFinalIK, "RootMotion", "BipedReferences");
    auto* manager = findClass(kFinalIK, "RootMotion", "SolverManager");
    auto* data = findClass(kHdrp, "UnityEngine.Rendering.HighDefinition", "HDAdditionalCameraData");
    api.GameObject = findClass(kCore, "UnityEngine", "GameObject");

    bool ok = true;
    ok &= find(api.Transform_set_position, transform, "set_position", {kVec3});
    ok &= find(api.Transform_set_rotation, transform, "set_rotation", {kQuat});
    ok &= find(api.Transform_get_localPosition, transform, "get_localPosition", {});
    ok &= find(api.Transform_set_localPosition, transform, "set_localPosition", {kVec3});
    ok &= find(api.Transform_set_localRotation, transform, "set_localRotation", {kQuat});
    ok &= find(api.Transform_get_parent, transform, "get_parent", {});
    ok &= find(api.Transform_get_localScale, transform, "get_localScale", {});
    ok &= find(api.Transform_set_localScale, transform, "set_localScale", {kVec3});
    api.Transform = il2cpp::typeObject(transform);
    ok &= api.Transform != nullptr;
    ok &= find(api.Transform_TransformPoint, transform, "TransformPoint", {kVec3});
    ok &= find(api.Transform_Find, transform, "Find", {kString});
    ok &= find(api.Transform_IsChildOf, transform, "IsChildOf", {kTransform});

    ok &= find(api.GameObject_ctor, api.GameObject, ".ctor", {kString});
    ok &= find(api.GameObject_Find, api.GameObject, "Find", {kString});
    ok &= find(api.GameObject_SetActive, api.GameObject, "SetActive", {kBool});
    ok &= find(api.GameObject_get_activeSelf, api.GameObject, "get_activeSelf", {});
    ok &= find(api.GameObject_get_transform, api.GameObject, "get_transform", {});
    ok &= find(api.Component_get_gameObject, component, "get_gameObject", {});
    ok &= find(api.Component_GetComponent, component, "GetComponent", {kType});
    ok &= find(api.GameObject_GetComponentInChildren, api.GameObject, "GetComponentInChildren", {kType, kBool});
    ok &= find(api.GameObject_GetComponentsInChildren, api.GameObject, "GetComponentsInChildren", {kType, kBool});
    ok &= find(api.Behaviour_get_enabled, behaviour, "get_enabled", {});
    ok &= find(api.Behaviour_set_enabled, behaviour, "set_enabled", {kBool});
    ok &= find(api.Renderer_get_enabled, renderer, "get_enabled", {});
    ok &= find(api.Renderer_set_enabled, renderer, "set_enabled", {kBool});
    ok &= find(api.Object_Destroy, object, "Destroy", {"UnityEngine.Object"});
    ok &= find(api.Object_DontDestroyOnLoad, object, "DontDestroyOnLoad", {"UnityEngine.Object"});

    ok &= find(api.Physics_Raycast, physics, "Raycast",
               {kVec3, kVec3, "UnityEngine.RaycastHit&", kFloat, kInt, "UnityEngine.QueryTriggerInteraction"});
    ok &= find(api.RaycastHit_get_collider, hit, "get_collider", {});
    auto* collider = findClass(kPhysics, "UnityEngine", "Collider");
    ok &= find(api.Physics_OverlapSphere, physics, "OverlapSphere",
               {kVec3, kFloat, kInt, "UnityEngine.QueryTriggerInteraction"});
    ok &= find(api.Collider_ClosestPoint, collider, "ClosestPoint", {kVec3});
    ok &= find(api.Collider_get_bounds, collider, "get_bounds", {});
    ok &= find(api.Collider_set_isTrigger, collider, "set_isTrigger", {kBool});
    ok &= find(api.Collider_get_attachedRigidbody, collider, "get_attachedRigidbody", {});
    auto* box = findClass(kPhysics, "UnityEngine", "BoxCollider");
    ok &= findType(api.BoxCollider, box);
    ok &= find(api.BoxCollider_set_size, box, "set_size", {kVec3});
    api.CharacterController = findClass(kPhysics, "UnityEngine", "CharacterController");
    ok &= api.CharacterController != nullptr;
    auto* filter = findClass(kCore, "UnityEngine", "MeshFilter");
    ok &= findType(api.MeshFilter, filter);
    ok &= find(api.MeshFilter_get_sharedMesh, filter, "get_sharedMesh", {});
    auto* mesh = findClass(kCore, "UnityEngine", "Mesh");
    ok &= find(api.Mesh_get_bounds, mesh, "get_bounds", {});
    auto* body = findClass(kPhysics, "UnityEngine", "Rigidbody");
    ok &= find(api.Rigidbody_get_isKinematic, body, "get_isKinematic", {});
    ok &= find(api.Rigidbody_get_mass, body, "get_mass", {});
    ok &= find(api.Rigidbody_set_velocity, body, "set_velocity", {kVec3});
    ok &= find(api.Rigidbody_Sleep, body, "Sleep", {});
    ok &= findType(api.Rigidbody, body);
    ok &= find(api.Rigidbody_AddForceAtPosition, body, "AddForceAtPosition", {kVec3, kVec3, "UnityEngine.ForceMode"});
    ok &= find(api.GameObject_AddComponent, api.GameObject, "AddComponent", {kType});
    ok &= find(api.GameObject_get_layer, api.GameObject, "get_layer", {});
    ok &= find(api.GameObject_set_layer, api.GameObject, "set_layer", {kInt});
    ok &= find(api.LayerMask_LayerToName, findClass(kCore, "UnityEngine", "LayerMask"), "LayerToName", {kInt});
    ok &= find(api.Transform_get_lossyScale, transform, "get_lossyScale", {});
    ok &= expectSize("RaycastHit", hit, 44) && il2cpp::fieldOffset(hit, "m_Point") == 0;

    auto* player = findClass(kGame, "TheForest.Utils", "LocalPlayer");
    ok &= find(api.LocalPlayer_get_GameObject, player, "get_GameObject", {});
    ok &= find(api.LocalPlayer_get_Inventory, player, "get_Inventory", {});
    ok &= find(api.LocalPlayer_get_CarryBody, player, "get_CarryBody", {});
    ok &= find(api.LocalPlayer_get_IsInGolfCart, player, "get_IsInGolfCart", {});
    ok &= find(api.LocalPlayer_get_IsInMidAction, player, "get_IsInMidAction", {});
    ok &= find(api.LocalPlayer_get_Vitals, player, "get_Vitals", {});
    auto* vitals = findClass(kGame, "", "Vitals");
    ok &= find(api.Vitals_get_Health, vitals, "get_Health", {});
    ok &= find(api.Vitals_get_Stamina, vitals, "get_Stamina", {});
    ok &= find(api.Vitals_get_Fullness, vitals, "get_Fullness", {});
    ok &= find(api.Vitals_get_Hydration, vitals, "get_Hydration", {});
    ok &= find(api.Vitals_get_Rested, vitals, "get_Rested", {});
    ok &= find(api.Vitals_ApplyDamage, vitals, "ApplyDamage", {kFloat});
    auto* gameInput = findClass("Sons.Input", "Sons.Input", "InputSystem");
    ok &= find(api.InputSystem_RumblePattern, gameInput, "Rumble", {kString, kBool});
    ok &= find(api.InputSystem_Rumble, gameInput, "Rumble", {kFloat, kFloat, kFloat});
    ok &= find(api.Vitals_SetHealth, vitals, "SetHealth", {kFloat});
    ok &= find(api.Vitals_LoadVitalsFromPlayerData, vitals, "LoadVitalsFromPlayerData", {"Sons.Player.PlayerState"});
    ok &= findOffset(api.stat_current, findClass("Sons.StatSystem", "Sons.StatSystem", "Stat"), "_currentValue");
    ok &= find(api.CarryBody_IsCarryingBody, findClass(kGame, "Sons.Gameplay.CarryBody", "CarryBody"),
               "IsCarryingBody", {});
    auto* inventory = findClass(kGame, "TheForest.Items.Inventory", "PlayerInventory");
    ok &= find(api.PlayerInventory_RemoveItem, inventory, "RemoveItem",
               {kInt, kInt, kBool, kBool, kBool, "Sons.Inventory.ItemInstance", kBool});
    ok &= find(api.PlayerInventory_get_RightHandItem, inventory, "get_RightHandItem", {});
    ok &= find(api.PlayerInventory_get_LeftHandItem, inventory, "get_LeftHandItem", {});
    ok &= find(api.PlayerInventory_get_HeldOnlyItemController, inventory, "get_HeldOnlyItemController", {});
    ok &= find(api.PlayerInventory_TryEquip, inventory, "TryEquip",
               {"Sons.Inventory.ItemInstance", kBool, kBool, "System.Nullable<Sons.Items.Core.EquipmentSlot>", kBool, kBool});
    ok &= find(api.PlayerInventory_DropRightHandItem, inventory, "DropRightHandItem", {kBool});
    ok &= find(api.PlayerInventory_DropItemInternal, inventory, "DropItemInternal",
               {kInt, "Sons.Inventory.ItemInstance", kBool, "UnityEngine.GameObject&", kInt});
    ok &= find(api.ItemUtils_CalculateDropPositionAndRotation, findClass(kGame, "TheForest.Items.Utils", "ItemUtils"),
               "CalculateDropPositionAndRotation",
               {kInt, "Sons.Inventory.ItemInstance", kBool, "UnityEngine.Vector3&", "UnityEngine.Quaternion&",
                "UnityEngine.Vector3&"});
    ok &= find(api.HeldOnlyItemController_get_Amount,
               findClass(kGame, "TheForest.Items.Special", "HeldOnlyItemController"), "get_Amount", {});
    auto* heldOnly = findClass(kGame, "TheForest.Items.Special", "HeldOnlyItemController");
    ok &= findOffset(api.heldOnly_items, heldOnly, "_heldOnlyItems");
    ok &= findOffset(api.heldOnly_itemId, heldOnly, "_heldItemId");
    auto* heldOnlyKind = il2cpp::nestedClass(heldOnly, "ControllerItemData");
    ok &= findOffset(api.heldOnlyKind_held, heldOnlyKind, "_held");
    ok &= findOffset(api.heldOnlyKind_itemId, heldOnlyKind, "_itemId");
    ok &= find(api.ItemInstance_get_Data, findClass(kGame, "Sons.Inventory", "ItemInstance"), "get_Data", {});
    ok &= findOffset(api.itemData_type, findClass("Sons.Item", "Sons.Items.Core", "ItemData"), "_type");
    ok &= findOffset(api.itemData_pickupPrefab, findClass("Sons.Item", "Sons.Items.Core", "ItemData"), "_pickupPrefab");
    ok &= findOffset(api.itemData_canNotBeStored, findClass("Sons.Item", "Sons.Items.Core", "ItemData"), "_canNotBeStored");
    ok &= findOffset(api.itemData_alwaysDropOnUnequip, findClass("Sons.Item", "Sons.Items.Core", "ItemData"),
                     "_alwaysDropOnUnequip");
    auto* types = findClass("Sons.Item", "Sons.Items.Core", "Types");
    for (const char* name : {"Weapon", "RangedWeapon", "Axe"}) {
        int flag = 0;
        ok &= il2cpp::enumValue(types, name, flag);
        api.itemTypes_weapons |= flag;
    }
    ok &= il2cpp::enumValue(types, "Droppable", api.itemTypes_droppable);
    ok &= il2cpp::enumValue(types, "Axe", api.itemTypes_axe);
    auto* events = findClass(kGame, "", "animEventsManager");
    ok &= findType(api.AnimEventsManager, events);
    ok &= find(api.AnimEventsManager_enableWeapon, events, "enableWeapon", {});
    ok &= find(api.AnimEventsManager_disableWeapon, events, "disableWeapon", {});
    ok &= find(api.AnimEventsManager_MeleeSwingAudio, events, "MeleeSwingAudio", {});
    auto* melee = findClass(kGame, "Sons.Weapon", "MeleeWeaponController");
    ok &= find(api.MeleeWeaponController_Update, melee, "Update", {});
    ok &= find(api.MeleeWeaponController_OnSwingWeapon, melee, "OnSwingWeapon", {"weaponInfo.SwingType"});
    ok &= findOffset(api.melee_weaponInfo, melee, "_weaponInfo");
    auto* weaponInfo = findClass(kGame, "", "weaponInfo");
    ok &= find(api.WeaponInfo_PlaySurfaceHitAudio, weaponInfo, "PlaySurfaceHitAudio", {kString});
    ok &= find(api.WeaponInfo_PlayArmourHitAudio, weaponInfo, "PlayArmourHitAudio", {"Sons.Weapon.DamageNode"});
    ok &= find(api.WeaponInfo_PlayHitFleshAudio, weaponInfo, "PlayHitFleshAudio", {});
    ok &= find(api.WeaponInfo_OnTriggerEnter, findClass(kGame, "", "weaponInfo"), "OnTriggerEnter",
               {"UnityEngine.Collider"});
    auto* rangedController = findClass(kGame, "Sons.Weapon", "RangedWeaponController");
    ok &= find(api.RangedWeaponController_UpdateLocalPlayer, rangedController, "UpdateLocalPlayer", {});
    ok &= find(api.RangedWeaponController_GetRangedWeapon, rangedController, "GetRangedWeapon", {});
    ok &= find(api.RangedWeaponController_ReloadAmmo, rangedController, "ReloadAmmo",
               {"Sons.Weapon.RangedWeapon", kBool});
    ok &= find(api.AnimationSounds_play, findClass(kGame, "FMOD", "FMOD_AnimationEventHandler"), "playFMODEvent", {kString});
    ok &= find(api.Sounds_playAt, findClass("Sons.FMOD", "", "FMODCommon"), "PlayOneshot", {kString, kTransform});
    ok &= find(api.RangedWeaponController_TriggerFireWeapon, rangedController, "TriggerFireWeapon", {});
    ok &= find(api.RangedWeaponController_SetIsReloading, rangedController, "SetIsReloading", {kBool});
    ok &= find(api.RangedWeaponController_OnAmmoSpent, rangedController, "OnAmmoSpent", {});
    ok &= find(api.BowWeaponController_OnAmmoSpent, findClass(kGame, "Sons.Weapon", "BowWeaponController"),
               "OnAmmoSpent", {});
    ok &= find(api.RangedWeaponController_OnReloadAction, rangedController, "OnReloadAction",
               {"UnityEngine.InputSystem.InputAction.CallbackContext"});
    constexpr const char* kThrowables[] = {"GrenadeWeaponController", "MolotovWeaponController", "SmallRockWeaponController",
                                           "TimeBombWeaponController", "FlareWeaponController", "SpearWeaponController"};
    for (size_t i = 0; i < std::size(kThrowables); ++i) {
        Throwable& kind = api.throwables[i];
        kind.name = kThrowables[i];
        auto* controller = findClass(kGame, "Sons.Weapon", kind.name);
        const bool spear = i + 1 == std::size(kThrowables);
        ok &= find(kind.leaveHand, controller, spear ? "OnItemLeavesHandEvent" : "OnItemLeavesHandCallback", {});
        ok &= find(kind.finish, controller, "AttackEndCallback", {});
        ok &= find(kind.isIdle, controller, "IsItemIdle", {});
    }
    auto* ranged = findClass(kGame, "Sons.Weapon", "RangedWeapon");
    ok &= find(api.RangedWeapon_GetProjectileTransform, ranged, "GetProjectileTransform", {});
    ok &= find(api.RangedWeapon_GetProjectileVisualTransform, ranged, "GetProjectileVisualTransform", {});
    ok &= findOffset(api.rangedController_constraint, rangedController, "_projectileTransformConstraint");
    ok &= findOffset(api.rangedController_charging, rangedController, "_isCharging");
    ok &= findOffset(api.rangedController_mustAim, rangedController, "_mustAimToFire");
    ok &= findOffset(api.rangedController_fireDelay, rangedController, "_fireDelay");
    ok &= findOffset(api.rangedController_sinceShot, rangedController, "_nextFireDelay");
    ok &= findOffset(api.rangedController_unequipping, rangedController, "_isUnequipping");
    auto* constraint = findClass("Sons.Weapon", "Sons.Weapon", "ProjectileTransformConstraint");
    ok &= findOffset(api.constraint_hasDefaults, constraint, "_hasCachedDefaults");
    ok &= findOffset(api.constraint_position, constraint, "_localPosition");
    ok &= findOffset(api.constraint_rotation, constraint, "_localRotation");
    ok &= find(api.RangedWeapon_ShootInternal, ranged, "ShootInternal", {kQuat});
    ok &= find(api.RangedWeapon_Throw, ranged, "Throw", {kVec3, kTransform, kVec3});
    auto* grabber = findClass(kGame, "Sons.Gameplay.Grabber", "GrabberSimplePhysicsTriggers");
    ok &= find(api.Grabber_Update, grabber, "Update", {});
    ok &= find(api.Grabber_OnTriggerStay, grabber, "OnTriggerStay", {"UnityEngine.Collider"});
    ok &= find(api.Grabber_CalculateTargetScore, grabber, "CalculateTargetScore", {"UnityEngine.Collider"});
    ok &= findOffset(api.grabber_layer, grabber, "_pickupLayer");
    ok &= findOffset(api.grabber_collider, grabber, "<FocusedCollider>k__BackingField");
    ok &= find(api.RangedWeapon_SimulateTrajectory, ranged, "SimulateTrajectory", {kVec3, kVec3});
    ok &= findOffset(api.ranged_ammo, ranged, "_ammo");
    auto* ammo = il2cpp::nestedClass(ranged, "Ammo");
    ok &= findOffset(api.ammo_count, ammo, "_currentCount");
    ok &= findOffset(api.ammo_capacity, ammo, "_maxCount");
    ok &= find(api.Ammo_IsAvailableInInventory, ammo, "IsAvailableInInventory", {});
    ok &= findOffset(api.ranged_isLocalPlayer, ranged, "_isLocalPlayer");
    ok &= findOffset(api.ranged_controller, ranged, "_rangedWeaponController");
    ok &= findOffset(api.ranged_trajectoryOffsetData, ranged, "_trajectoryOffsetData");
    ok &= findOffset(api.ranged_trajectoryPath, ranged, "_trajectoryPathInstance");
    ok &= findOffset(api.trajectoryOffset_arcAngle, findClass(kGame, "", "ProjectileTrajectoryOffsetData"),
                     "_arcAngleOffset");
    ok &= findOffset(api.weapon_physicalSpawnPoint, findClass("BulletBallistics", "Ballistics", "Weapon"),
                     "physicalSpawnPoint");
    LOG_INFO("Item types that are weapons: 0x%X", api.itemTypes_weapons);
    auto* icon = findClass("Sons.Gui", "Sons.Gui.Input", "DynamicInputIcon");
    ok &= find(api.DynamicInputIcon_Update, icon, "Update", {});
    ok &= findOffset(api.inputIcon_action, icon, "_actionId");
    auto* cursorState = findClass("Sons.Input", "Sons.Input", "InputCursorState");
    ok &= find(api.InputCursorState_GetInstances, cursorState, "GetInstances", {});
    ok &= findOffset(api.cursorState_priority, cursorState, "_priority");
    ok &= findOffset(api.cursorState_enabled, cursorState, "_enabled");
    ok &= find(api.LocalPlayer_get_MainCam, player, "get_MainCam", {});
    ok &= find(api.LocalPlayer_GetSteadyCamPos, player, "GetSteadyCamPos", {});
    ok &= find(api.ActiveWorldLocation_get_Transform, findClass("Endnight", "Endnight.Utilities", "ActiveWorldLocation"),
               "get_Transform", {});
    ok &= find(api.ConstructionManager_LastUpdate, findClass("Sons.Construction", "Construction", "ConstructionManager"),
               "Endnight.Animation.ILastUpdateProxyReceiver.LastUpdate", {});
    auto* structurePlace = findClass(kGame, "TheForest.Player.Actions", "PlayerStructurePlaceAction");
    ok &= find(api.PlayerStructurePlaceAction_LateUpdate, structurePlace, "LateUpdate", {});
    ok &= findOffset(api.structurePlace_active, structurePlace, "<InPlacementMode>k__BackingField");
    ok &= findOffset(api.structurePlace_operation, structurePlace, "_activePlaceOperation");
    ok &= findOffset(api.structurePlace_multiple, structurePlace, "_multiplePlaceOperation");
    ok &= find(api.LocalPlayer_get_InventoryCam, player, "get_InventoryCam", {});
    ok &= find(api.LocalPlayer_get_FpCharacter, player, "get_FpCharacter", {});
    ok &= find(api.LocalPlayer_get_MainRotator, player, "get_MainRotator", {});
    ok &= find(api.LocalPlayer_get_CamRotator, player, "get_CamRotator", {});
    auto* mouseEvents = findClass(kGame, "", "CameraMouseEvents");
    ok &= findType(api.CameraMouseEvents, mouseEvents);
    ok &= findOffset(api.mouseEvents_layerMask, mouseEvents, "layerMask");
    ok &= findOffset(api.mouseEvents_range, mouseEvents, "_detectRange");
    ok &= findOffset(api.mouseEvents_holdAngle, mouseEvents, "_rayAngleThreshold");
    ok &= findOffset(api.mouseEvents_selected, mouseEvents, "_selectedObject");
    ok &= findOffset(api.mouseEvents_wide, mouseEvents, "useSpherecast");
    ok &= findOffset(api.mouseEvents_rayOverride, mouseEvents, "RayOverride");
    ok &= findOffset(api.mouseEvents_rayOverrideVrOnly, mouseEvents, "RayOverrideVrOnly");
    auto* item = findClass(kGame, "Sons.Inventory", "InventoryLayoutItem");
    ok &= find(api.InventoryLayoutItem_OnEnable, item, "OnEnable", {});
    ok &= findOffset(api.layoutItem_reach, item, "_colliderActivationRange");
    ok &= find(api.HudGui_GetContextWindowScreenPosition, findClass(kGame, "", "HudGui"),
               "GetContextWindowScreenPosition", {});
    auto* crafting = findClass(kGame, "Sons.Crafting", "CraftingSystem");
    ok &= find(api.CraftingSystem_get_Instance, crafting, "get_Instance", {});
    ok &= findOffset(api.crafting_ingredients, crafting, "<CurrentIngredients>k__BackingField");
    ok &= findType(api.BipedIK, biped);
    ok &= findType(api.Renderer, renderer);
    ok &= findType(api.InventoryCursorController, cursor);
    ok &= findType(api.LayoutItemCursorSnapping, findClass(kGame, "Sons.Inventory", "LayoutItemCursorSnapping"));
    ok &= findType(api.HDAdditionalCameraData, data);
    ok &= find(api.FirstPersonCharacter_SetRunning, character, "SetRunning", {kBool});
    ok &= find(api.FirstPersonCharacter_CanCrouch, character, "CanCrouch", {});
    ok &= find(api.FirstPersonCharacter_StandUp, character, "StandUp", {});
    ok &= findOffset(api.character_shouldCrouch, character, "_shouldCrouch");
    ok &= findOffset(api.character_crouching, character, "<IsCrouchActive>k__BackingField");
    ok &= findOffset(api.character_noRoomToStand, character, "_crouchHeightBlocked");
    ok &= find(api.SolverManager_LateUpdate, manager, "LateUpdate", {});
    ok &= find(api.PlayerAnimatorControl_UpdateCameraAngleParams, animatorControl, "UpdateCameraAngleParams", {kFloat});
    ok &= find(api.PlayerAnimatorControl_TrackNodding, animatorControl, "TrackNodding", {kFloat});
    ok &= find(api.PlayerAnimatorControl_get_IsSwimming, animatorControl, "get_IsSwimming", {});
    ok &= findOffset(api.animatorControl_isNetworkPlayer, animatorControl, "_isNetworkPlayer");

    ok &= findOffset(api.biped_solvers, biped, "solvers");
    ok &= findOffset(api.biped_references, biped, "references");
    ok &= findOffset(api.solvers_leftHand, solvers, "leftHand");
    ok &= findOffset(api.solvers_rightHand, solvers, "rightHand");
    ok &= findOffset(api.references_pelvis, references, "pelvis");
    ok &= findOffset(api.references_leftUpperArm, references, "leftUpperArm");
    ok &= findOffset(api.references_rightUpperArm, references, "rightUpperArm");
    ok &= findOffset(api.references_rightForearm, references, "rightForearm");
    ok &= findOffset(api.references_rightHand, references, "rightHand");
    ok &= findOffset(api.references_leftForearm, references, "leftForearm");
    ok &= findOffset(api.references_leftHand, references, "leftHand");
    ok &= findOffset(api.references_leftCalf, references, "leftCalf");
    ok &= findOffset(api.references_rightCalf, references, "rightCalf");
    ok &= findOffset(api.ik_position, limb, "IKPosition");
    ok &= findOffset(api.ik_positionWeight, limb, "IKPositionWeight");
    ok &= findOffset(api.ik_rotation, limb, "IKRotation");
    ok &= findOffset(api.ik_rotationWeight, limb, "IKRotationWeight");
    ok &= findOffset(api.ik_bendModifier, limb, "bendModifier");
    ok &= findOffset(api.ik_bendModifierWeight, limb, "bendModifierWeight");
    ok &= findOffset(api.ik_bendGoal, limb, "bendGoal");

    ok &= findOffset(api.cameraData_clearColorMode, data, "clearColorMode");
    ok &= findOffset(api.cameraData_volumeLayerMask, data, "volumeLayerMask");
    ok &= findOffset(api.cameraData_customRendering, data, "customRenderingSettings");
    ok &= findOffset(api.cameraData_frameSettings, data, "m_RenderingPathCustomFrameSettings");
    ok &= findOffset(api.cameraData_frameSettingsMask, data, "renderingPathCustomFrameSettingsOverrideMask");
    auto* settings = findClass(kHdrp, "UnityEngine.Rendering.HighDefinition", "FrameSettings");
    auto* mask = findClass(kHdrp, "UnityEngine.Rendering.HighDefinition", "FrameSettingsOverrideMask");
    ok &= il2cpp::fieldOffset(settings, "bitDatas") == 0;
    ok &= expectSize("FrameSettingsOverrideMask", mask, 16);
    return ok;
}

} // namespace

bool resolve(bool withEngineFunctions) {
    using il2cpp::fieldOffset;
    using il2cpp::findClass;

    auto* object = findClass(kCore, "UnityEngine", "Object");
    auto* component = findClass(kCore, "UnityEngine", "Component");
    auto* camera = findClass(kCore, "UnityEngine", "Camera");
    auto* transform = findClass(kCore, "UnityEngine", "Transform");
    auto* graphics = findClass(kCore, "UnityEngine", "Graphics");
    auto* descriptor = findClass(kCore, "UnityEngine", "RenderTextureDescriptor");
    auto* rti = findClass(kCore, "UnityEngine.Rendering", "RenderTargetIdentifier");
    auto* culling = findClass(kCore, "UnityEngine.Rendering", "ScriptableCullingParameters");
    auto* layout = findClass(kSrpCore, "UnityEngine.Experimental.Rendering", "XRLayout");
    auto* pass = findClass(kSrpCore, "UnityEngine.Experimental.Rendering", "XRPass");
    auto* view = findClass(kSrpCore, "UnityEngine.Experimental.Rendering", "XRView");
    auto* passInfo = findClass(kSrpCore, "UnityEngine.Experimental.Rendering", "XRPassCreateInfo");
    auto* pipeline = findClass(kHdrp, "UnityEngine.Rendering.HighDefinition", "HDRenderPipeline");
    auto* screen = findClass(kCore, "UnityEngine", "Screen");
    auto* cursor = findClass(kCore, "UnityEngine", "Cursor");
    auto* context = findClass(kCore, "UnityEngine.Rendering", "ScriptableRenderContext");
    auto* features = findClass(kCore, "UnityEngine.Rendering", "SupportedRenderingFeatures");
    auto* mouse = findClass("Unity.InputSystem", "UnityEngine.InputSystem", "Mouse");
    auto* mouseState = findClass("Unity.InputSystem", "UnityEngine.InputSystem.LowLevel", "MouseState");
    auto* inputDevice = findClass("Unity.InputSystem", "UnityEngine.InputSystem", "InputDevice");
    auto* nativeInput = findClass("UnityEngine.InputModule", "UnityEngineInternal.Input", "NativeInputSystem");
    api.RenderTexture = findClass(kCore, "UnityEngine", "RenderTexture");
    api.CommandBuffer = findClass(kCore, "UnityEngine.Rendering", "CommandBuffer");

    bool ok = true;
    ok &= find(api.Object_get_name, object, "get_name", {});
    ok &= find(api.Object_set_hideFlags, object, "set_hideFlags", {"UnityEngine.HideFlags"});

    ok &= find(api.Component_get_transform, component, "get_transform", {});
    ok &= find(api.Camera_get_cameraType, camera, "get_cameraType", {});
    ok &= find(api.Camera_get_cullingMask, camera, "get_cullingMask", {});
    auto* quality = findClass(kCore, "UnityEngine", "QualitySettings");
    ok &= find(api.DisplaySettings_SetTargetFrameRate,
               findClass("Sons.SettingsWrappers", "Sons.Settings", "DisplaySettings"), "SetTargetFrameRate", {kFloat});
    ok &= find(api.JobsUtility_get_JobWorkerCount,
               findClass("UnityEngine.CoreModule", "Unity.Jobs.LowLevel.Unsafe", "JobsUtility"), "get_JobWorkerCount", {});
    ok &= find(api.QualitySettings_get_vSyncCount, quality, "get_vSyncCount", {});
    ok &= find(api.QualitySettings_set_vSyncCount, quality, "set_vSyncCount", {kInt});
    ok &= find(api.Camera_set_cullingMask, camera, "set_cullingMask", {kInt});
    ok &= find(api.Camera_get_targetTexture, camera, "get_targetTexture", {});
    ok &= find(api.Camera_get_nearClipPlane, camera, "get_nearClipPlane", {});
    ok &= find(api.Camera_set_nearClipPlane, camera, "set_nearClipPlane", {kFloat});
    ok &= find(api.Camera_get_farClipPlane, camera, "get_farClipPlane", {});
    ok &= find(api.Camera_set_projectionMatrix, camera, "set_projectionMatrix", {kMat4});
    ok &= find(api.Camera_set_worldToCameraMatrix, camera, "set_worldToCameraMatrix", {kMat4});
    ok &= find(api.Camera_ResetProjectionMatrix, camera, "ResetProjectionMatrix", {});
    ok &= find(api.Camera_TryGetCullingParameters, camera, "TryGetCullingParameters",
               {kBool, "UnityEngine.Rendering.ScriptableCullingParameters&"});

    ok &= find(api.Transform_get_position, transform, "get_position", {});
    ok &= find(api.Transform_get_rotation, transform, "get_rotation", {});

    ok &= find(api.RenderTexture_ctor, api.RenderTexture, ".ctor",
               {kInt, kInt, kInt, "UnityEngine.Experimental.Rendering.GraphicsFormat"});
    ok &= find(api.RenderTexture_Create, api.RenderTexture, "Create", {});
    ok &= find(api.RenderTexture_get_descriptor, api.RenderTexture, "get_descriptor", {});
    ok &= find(api.CommandBuffer_ctor, api.CommandBuffer, ".ctor", {});
    ok &= find(api.CommandBuffer_Clear, api.CommandBuffer, "Clear", {});
    ok &= find(api.CommandBuffer_IssuePluginEventAndData, api.CommandBuffer, "IssuePluginEventAndData",
               {kIntPtr, kInt, kIntPtr});
    ok &= find(api.CommandBuffer_Blit, api.CommandBuffer, "Blit", {kRti, kRti, kVec2, kVec2, kInt, kInt});
    ok &= find(api.CommandBuffer_SetRenderTarget, api.CommandBuffer, "SetRenderTarget", {kRti});
    ok &= find(api.CommandBuffer_ClearRenderTarget, api.CommandBuffer, "ClearRenderTarget",
               {kBool, kBool, "UnityEngine.Color"});
    ok &= find(api.Graphics_ExecuteCommandBuffer, graphics, "ExecuteCommandBuffer",
               {"UnityEngine.Rendering.CommandBuffer"});
    ok &= find(api.RenderTargetIdentifier_fromTexture, rti, ".ctor", {"UnityEngine.Texture"});
    ok &= find(api.RenderTargetIdentifier_fromBuiltin, rti, ".ctor",
               {"UnityEngine.Rendering.BuiltinRenderTextureType"});

    ok &= find(api.Screen_get_width, screen, "get_width", {});
    ok &= find(api.Screen_get_height, screen, "get_height", {});
    ok &= find(api.Cursor_get_visible, cursor, "get_visible", {});
    ok &= find(api.Cursor_get_lockState, cursor, "get_lockState", {});
    ok &= find(api.Context_ExecuteCommandBuffer, context, "ExecuteCommandBuffer",
               {"UnityEngine.Rendering.CommandBuffer"});
    ok &= find(api.Context_DrawUIOverlay, context, "DrawUIOverlay", {kCamera});
    ok &= find(api.Context_Submit, context, "Submit", {});
    ok &= find(api.RenderingFeatures_get_active, features, "get_active", {});
    ok &= find(api.RenderingFeatures_get_rendersUIOverlay, features, "get_rendersUIOverlay", {});
    ok &= find(api.RenderingFeatures_set_rendersUIOverlay, features, "set_rendersUIOverlay", {kBool});

    ok &= find(api.Mouse_get_current, mouse, "get_current", {});
    ok &= find(api.Keyboard_get_current, findClass(kInput, "UnityEngine.InputSystem", "Keyboard"), "get_current", {});
    ok &= find(api.InputSystem_get_settings, findClass(kInput, "UnityEngine.InputSystem", "InputSystem"), "get_settings",
               {});
    auto* inputSettings = findClass(kInput, "UnityEngine.InputSystem", "InputSettings");
    ok &= find(api.InputSettings_get_backgroundBehavior, inputSettings, "get_backgroundBehavior", {});
    ok &= find(api.InputSettings_set_backgroundBehavior, inputSettings, "set_backgroundBehavior",
               {"UnityEngine.InputSystem.InputSettings.BackgroundBehavior"});
    ok &= find(api.InputDevice_get_deviceId, inputDevice, "get_deviceId", {});
    ok &= find(api.InputSystem_AddDevice, findClass(kInput, "UnityEngine.InputSystem", "InputSystem"), "AddDevice",
               {kString, kString, kString});
    auto* iconDatabase = findClass("Sons.Gui", "Sons.Gui.Input", "IconAssetDatabase");
    ok &= find(api.IconAssetDatabase_GetIcon, iconDatabase, "GetIcon", {kString, "System.Boolean&"});
    ok &= findOffset(api.iconDatabase_default, iconDatabase, "_defaultIconAsset");
    auto* inputIcon = findClass("Sons.Gui", "Sons.Gui.Input", "DynamicInputIcon");
    ok &= findType(api.DynamicInputIcon, inputIcon);
    ok &= find(api.DynamicInputIcon_Refresh, inputIcon, "InvalidateInstancesAndRefresh", {});
    ok &= findOffset(api.inputIcon_initialized, inputIcon, "_initalized"); // sic
    ok &= find(api.InputBindingData_Get, findClass("Sons.Gui", "Sons.Gui.Input", "InputBindingData"), "Get",
               {"Sons.Gui.Input.InputMapType", kString, "System.String&", "System.Boolean&"});
    ok &= find(api.Input_get_currentTime, nativeInput, "get_currentTime", {});
    ok &= find(api.Input_QueueInputEvent, nativeInput, "QueueInputEvent", {kIntPtr});
    ok &= fieldOffset(mouseState, "scroll") == 16 && fieldOffset(mouseState, "buttons") == 24 &&
          fieldOffset(mouseState, "clickCount") == 28;

    ok &= find(api.HDRenderPipeline_Render, pipeline, "Render",
               {"UnityEngine.Rendering.ScriptableRenderContext", "System.Collections.Generic.List<UnityEngine.Camera>"});
    ok &= find(api.XRLayout_AddCamera, layout, "AddCamera", {kCamera, kBool});
    ok &= find(api.XRLayout_AddPass, layout, "AddPass", {kCamera, kXRPass});
    ok &= find(api.XRPass_CreateDefault, pass, "CreateDefault",
               {"UnityEngine.Experimental.Rendering.XRPassCreateInfo"});
    ok &= find(api.XRPass_AddView, pass, "AddView", {kXRView});
    ok &= find(api.XRView_ctor, view, ".ctor", {kMat4, kMat4, "UnityEngine.Rect", "UnityEngine.Mesh", kInt});

    ok &= expectSize("RenderTargetIdentifier", rti, sizeof(RenderTargetIdentifier));
    ok &= expectSize("RenderTextureDescriptor", descriptor, sizeof(RenderTextureDescriptor));
    ok &= expectSize("ScriptableRenderContext", context, sizeof(void*));
    ok &= expectSize("XRView", view, sizeof(XRView));

    api.passInfoSize = il2cpp::valueSize(passInfo);
    api.cullingParametersSize = il2cpp::valueSize(culling);
    api.passInfo_renderTarget = fieldOffset(passInfo, "renderTarget");
    api.passInfo_renderTargetDesc = fieldOffset(passInfo, "renderTargetDesc");
    api.passInfo_cullingParameters = fieldOffset(passInfo, "cullingParameters");
    api.passInfo_multipassId = fieldOffset(passInfo, "multipassId");
    api.passInfo_cullingPassId = fieldOffset(passInfo, "cullingPassId");
    ok &= findOffset(api.culling_stereoView, culling, "m_StereoViewMatrix");
    ok &= findOffset(api.culling_stereoProjection, culling, "m_StereoProjectionMatrix");
    ok &= api.passInfoSize > 0 && api.cullingParametersSize > 0 && api.passInfo_renderTarget >= 0 &&
          api.passInfo_renderTargetDesc >= 0 && api.passInfo_cullingParameters >= 0 &&
          api.passInfo_multipassId >= 0 && api.passInfo_cullingPassId >= 0;
    LOG_INFO("XRPassCreateInfo %d bytes: target +0x%X, descriptor +0x%X, culling +0x%X (%d bytes), "
             "multipassId +0x%X, cullingPassId +0x%X",
             api.passInfoSize, api.passInfo_renderTarget, api.passInfo_renderTargetDesc,
             api.passInfo_cullingParameters, api.cullingParametersSize, api.passInfo_multipassId,
             api.passInfo_cullingPassId);

    ok &= resolvePlayer();

    if (withEngineFunctions) {
        api.Camera_ResetWorldToCameraMatrix = reinterpret_cast<void (*)(Object*)>(
            il2cpp::findIcall("UnityEngine.Camera::ResetWorldToCameraMatrix"));
        api.LineRenderer_set_startWidth = reinterpret_cast<void (*)(Object*, float)>(
            il2cpp::findIcall("UnityEngine.LineRenderer::set_startWidth"));
        api.LineRenderer_set_endWidth = reinterpret_cast<void (*)(Object*, float)>(
            il2cpp::findIcall("UnityEngine.LineRenderer::set_endWidth"));
        api.JobsUtility_SetWorkerCount = reinterpret_cast<void (*)(int)>(il2cpp::findIcall(
            "Unity.Jobs.LowLevel.Unsafe.JobsUtility::SetJobQueueMaximumActiveThreadCount"));
        api.JobsUtility_ResetWorkerCount = reinterpret_cast<void (*)()>(
            il2cpp::findIcall("Unity.Jobs.LowLevel.Unsafe.JobsUtility::ResetJobWorkerCount"));
        api.Texture_GetNativeTexturePtr =
            reinterpret_cast<void* (*)(Object*)>(il2cpp::findIcall("UnityEngine.Texture::GetNativeTexturePtr"));
        api.Physics_ComputePenetration = reinterpret_cast<decltype(api.Physics_ComputePenetration)>(
            il2cpp::findIcall("UnityEngine.Physics::Query_ComputePenetration_Injected"));
        ok &= api.Physics_ComputePenetration != nullptr;
        ok &= api.LineRenderer_set_startWidth != nullptr && api.LineRenderer_set_endWidth != nullptr;
        ok &= api.Camera_ResetWorldToCameraMatrix != nullptr && api.Texture_GetNativeTexturePtr != nullptr;
    }
    return ok;
}

Object* createTexture(int width, int height, int depthBits) {
    Object* texture = il2cpp::newObject(api.RenderTexture);
    api.RenderTexture_ctor(texture, width, height, depthBits, kGraphicsFormatR8G8B8A8Srgb);
    // Nothing in the scene refers to it, so a scene load would otherwise unload it as unused.
    api.Object_set_hideFlags(texture, kHideAndDontSave);
    il2cpp::pin(texture);
    // Created now: the native handle of a texture that does not exist yet is null.
    if (!api.RenderTexture_Create(texture)) {
        LOG_ERROR("Could not create a %dx%d texture", width, height);
        return nullptr;
    }
    return texture;
}

Object* createCommandBuffer() {
    Object* commands = il2cpp::newObject(api.CommandBuffer);
    api.CommandBuffer_ctor(commands);
    il2cpp::pin(commands);
    return commands;
}

} // namespace sonsvr::unity
