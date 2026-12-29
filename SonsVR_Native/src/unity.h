#pragma once

// The engine and HDRP members this mod calls. Resolved by name and full signature, so a game update
// that moves code around is harmless and one that changes a signature is reported instead of crashing.

#include "il2cpp_api.h"
#include "xr_math.h"

#include <cstdint>

namespace sonsvr::unity {

using il2cpp::Method;
using il2cpp::Object;

// UnityEngine.Rendering.RenderTargetIdentifier, only ever filled in by its own constructors.
struct RenderTargetIdentifier {
    alignas(8) uint8_t raw[40] = {};
};

// UnityEngine.Experimental.Rendering.XRView, likewise.
struct XRView {
    alignas(8) uint8_t raw[0xA8] = {};
};

// UnityEngine.RenderTextureDescriptor, only ever copied around.
struct RenderTextureDescriptor {
    alignas(4) uint8_t raw[0x34] = {};
};

struct Color {
    float r = 0, g = 0, b = 0, a = 0;
};

struct Bounds {
    Vec3 center, extents;
};
struct RaycastHit {
    Vec3 point, normal;
    uint8_t rest[20] = {};
};
static_assert(sizeof(RaycastHit) == 44);
constexpr int kDefaultTriggers = 0, kIgnoreTriggers = 1; // QueryTriggerInteraction

// A kind of thing the player throws: what its controller does when the animation says so.
struct Throwable {
    const char* name = "";
    Method<void(Object*)> leaveHand, finish;
    Method<bool(Object*)> isIdle;
};

struct Api {
    // UnityEngine.Object
    Method<il2cpp::String*(Object*)> Object_get_name;
    Method<void(Object*, int)> Object_set_hideFlags;

    // Camera
    Method<Object*(Object*)> Component_get_transform;
    Method<int(Object*)> Camera_get_cameraType;
    Method<int(Object*)> Camera_get_cullingMask;
    Method<Object*(Object*)> Camera_get_targetTexture;
    Method<float(Object*)> Camera_get_nearClipPlane;
    Method<void(Object*, float)> Camera_set_nearClipPlane;
    Method<float(Object*)> Camera_get_farClipPlane;
    Method<void(Object*, Mat4)> Camera_set_projectionMatrix;
    Method<void(Object*, Mat4)> Camera_set_worldToCameraMatrix;
    Method<void(Object*)> Camera_ResetProjectionMatrix;
    Method<bool(Object*, bool, void*)> Camera_TryGetCullingParameters;

    Method<void(Object*, int)> Camera_set_cullingMask;

    // Frame rate
    Method<void(float)> DisplaySettings_SetTargetFrameRate;
    void (*JobsUtility_SetWorkerCount)(int) = nullptr; // optional
    void (*JobsUtility_ResetWorkerCount)() = nullptr;
    Method<int()> JobsUtility_get_JobWorkerCount;
    Method<int()> QualitySettings_get_vSyncCount;
    Method<void(int)> QualitySettings_set_vSyncCount;

    // Transform
    Method<Vec3(Object*)> Transform_get_position;
    Method<Quat(Object*)> Transform_get_rotation;
    Method<void(Object*, Vec3)> Transform_set_position;
    Method<void(Object*, Quat)> Transform_set_rotation;
    Method<Vec3(Object*)> Transform_get_localPosition;
    Method<void(Object*, Vec3)> Transform_set_localPosition;
    Method<void(Object*, Quat)> Transform_set_localRotation;
    Method<Vec3(Object*)> Transform_get_localScale;
    Method<void(Object*, Vec3)> Transform_set_localScale;
    Object* Transform = nullptr; // System.Type
    Method<Object*(Object*)> Transform_get_parent;
    Method<Vec3(Object*, Vec3)> Transform_TransformPoint;
    Method<Object*(Object*, il2cpp::String*)> Transform_Find;
    Method<bool(Object*, Object*)> Transform_IsChildOf;

    // Objects and components
    il2cpp::Class* GameObject = nullptr;
    Method<void(Object*, il2cpp::String*)> GameObject_ctor;
    Method<Object*(il2cpp::String*)> GameObject_Find;
    Method<void(Object*, bool)> GameObject_SetActive;
    Method<bool(Object*)> GameObject_get_activeSelf;
    Method<Object*(Object*)> GameObject_get_transform;
    Method<Object*(Object*)> Component_get_gameObject;
    Method<Object*(Object*, Object*)> Component_GetComponent;
    Method<Object*(Object*, Object*, bool)> GameObject_GetComponentInChildren;
    Method<il2cpp::Array*(Object*, Object*, bool)> GameObject_GetComponentsInChildren;
    Method<bool(Object*)> Behaviour_get_enabled;
    Method<void(Object*, bool)> Behaviour_set_enabled;
    Method<bool(Object*)> Renderer_get_enabled;
    Method<void(Object*, bool)> Renderer_set_enabled;
    Method<void(Object*)> Object_Destroy;
    Method<void(Object*)> Object_DontDestroyOnLoad;

    // Physics
    Method<bool(Vec3, Vec3, RaycastHit*, float, int, int)> Physics_Raycast;
    Method<Object*(RaycastHit*)> RaycastHit_get_collider;
    Method<il2cpp::Array*(Vec3, float, int, int)> Physics_OverlapSphere;
    Method<Vec3(Object*, Vec3)> Collider_ClosestPoint;
    Method<Bounds(Object*)> Collider_get_bounds;
    Method<void(Object*, bool)> Collider_set_isTrigger;
    Method<Object*(Object*)> Collider_get_attachedRigidbody;
    Method<void(Object*, Vec3)> BoxCollider_set_size;
    Method<Object*(Object*)> MeshFilter_get_sharedMesh;
    Method<Bounds(Object*)> Mesh_get_bounds;
    Method<bool(Object*)> Rigidbody_get_isKinematic;
    Method<float(Object*)> Rigidbody_get_mass;
    Method<void(Object*, Vec3)> Rigidbody_set_velocity;
    Method<void(Object*)> Rigidbody_Sleep;
    Object* Rigidbody = nullptr; // System.Type
    Method<void(Object*, Vec3, Vec3, int)> Rigidbody_AddForceAtPosition;
    Method<Object*(Object*, Object*)> GameObject_AddComponent;
    Method<int(Object*)> GameObject_get_layer;
    Method<void(Object*, int)> GameObject_set_layer;
    Method<il2cpp::String*(int)> LayerMask_LayerToName;
    Method<Vec3(Object*)> Transform_get_lossyScale;
    il2cpp::Class* CharacterController = nullptr;
    Object *BoxCollider = nullptr, *MeshFilter = nullptr; // System.Type
    Method<Object*()> CraftingSystem_get_Instance;
    Method<Object*()> InputCursorState_GetInstances; // a List, everything that wants or forbids a cursor
    Method<void(Object*)> InventoryLayoutItem_OnEnable;
    Method<uint64_t()> HudGui_GetContextWindowScreenPosition; // a Vector2, returned in a register

    // Textures and commands
    il2cpp::Class* RenderTexture = nullptr;
    Method<void(Object*, int, int, int, int)> RenderTexture_ctor;
    Method<bool(Object*)> RenderTexture_Create;
    Method<RenderTextureDescriptor(Object*)> RenderTexture_get_descriptor;
    il2cpp::Class* CommandBuffer = nullptr;
    Method<void(Object*)> CommandBuffer_ctor;
    Method<void(Object*)> CommandBuffer_Clear;
    Method<void(Object*, void*, int, void*)> CommandBuffer_IssuePluginEventAndData;
    Method<void(Object*, RenderTargetIdentifier, RenderTargetIdentifier, Vec2, Vec2, int, int)> CommandBuffer_Blit;
    Method<void(Object*, RenderTargetIdentifier)> CommandBuffer_SetRenderTarget;
    Method<void(Object*, bool, bool, Color)> CommandBuffer_ClearRenderTarget;
    Method<void(Object*)> Graphics_ExecuteCommandBuffer;
    Method<void(RenderTargetIdentifier*, Object*)> RenderTargetIdentifier_fromTexture;
    Method<void(RenderTargetIdentifier*, int)> RenderTargetIdentifier_fromBuiltin;

    // Interface. The context is a structure holding one pointer, and its methods take its address.
    Method<int()> Screen_get_width;
    Method<int()> Screen_get_height;
    Method<bool()> Cursor_get_visible;
    Method<int()> Cursor_get_lockState;
    Method<void(void**, Object*)> Context_ExecuteCommandBuffer;
    Method<void(void**, Object*)> Context_DrawUIOverlay;
    Method<void(void**)> Context_Submit;
    Method<Object*()> RenderingFeatures_get_active;
    Method<bool(Object*)> RenderingFeatures_get_rendersUIOverlay;
    Method<void(Object*, bool)> RenderingFeatures_set_rendersUIOverlay;

    Method<Object*()> Mouse_get_current;
    Method<Object*()> Keyboard_get_current;
    Method<Object*()> InputSystem_get_settings;
    Method<int(Object*)> InputSettings_get_backgroundBehavior;
    Method<void(Object*, int)> InputSettings_set_backgroundBehavior;
    Method<int(Object*)> InputDevice_get_deviceId;
    Method<Object*(il2cpp::String*, il2cpp::String*, il2cpp::String*)> InputSystem_AddDevice;
    Method<Object*(Object*, int, il2cpp::String*, il2cpp::String**, bool*)> InputBindingData_Get;
    Method<Object*(Object*, il2cpp::String*, bool*)> IconAssetDatabase_GetIcon;
    Object* DynamicInputIcon = nullptr; // type
    Method<void(Object*)> DynamicInputIcon_Refresh;
    int inputIcon_initialized = 0;
    int iconDatabase_default = 0; // the empty key
    Method<double()> Input_get_currentTime;
    Method<void(void*)> Input_QueueInputEvent;

    // Prompts and what is held
    Method<void(Object*)> DynamicInputIcon_Update;
    int inputIcon_action = 0;
    Method<Object*()> LocalPlayer_get_Inventory;
    Method<Object*()> LocalPlayer_get_CarryBody;
    Method<bool()> LocalPlayer_get_IsInGolfCart;
    Method<bool()> LocalPlayer_get_IsInMidAction;
    Method<Object*()> LocalPlayer_get_Vitals;
    Method<Object*(Object*)> Vitals_get_Health;
    Method<Object*(Object*)> Vitals_get_Stamina;
    Method<Object*(Object*)> Vitals_get_Fullness;
    Method<Object*(Object*)> Vitals_get_Hydration;
    Method<Object*(Object*)> Vitals_get_Rested;
    Method<void(Object*, float)> Vitals_ApplyDamage;
    Method<bool(il2cpp::String*, bool)> InputSystem_RumblePattern;
    Method<bool(float, float, float)> InputSystem_Rumble;
    Method<void(Object*, float)> Vitals_SetHealth;
    Method<void(Object*, Object*)> Vitals_LoadVitalsFromPlayerData;
    int stat_current = 0;
    Method<bool(Object*, int, int, bool, bool, bool, Object*, bool)> PlayerInventory_RemoveItem;
    Method<bool(Object*)> CarryBody_IsCarryingBody;
    Method<Object*(Object*)> PlayerInventory_get_RightHandItem, PlayerInventory_get_LeftHandItem;
    Method<Object*(Object*)> PlayerInventory_get_HeldOnlyItemController;
    // An item, whether it was picked up in the world, two flags, a Nullable<EquipmentSlot>, two more flags
    Method<bool(Object*, Object*, bool, bool, uint64_t, bool, bool)> PlayerInventory_TryEquip;
    Method<void(Object*, bool)> PlayerInventory_DropRightHandItem;
    Method<void(int, Object*, bool, Object**, int)> PlayerInventory_DropItemInternal; // gives the new object
    Method<void(int, Object*, bool, Vec3*, Quat*, Vec3*)> ItemUtils_CalculateDropPositionAndRotation;
    Method<int(Object*)> HeldOnlyItemController_get_Amount;
    int heldOnly_items = 0, heldOnly_itemId = 0;
    int heldOnlyKind_held = 0, heldOnlyKind_itemId = 0;
    Method<Object*(Object*)> ItemInstance_get_Data;
    int itemData_type = 0;
    int itemData_pickupPrefab = 0;
    int itemData_canNotBeStored = 0, itemData_alwaysDropOnUnequip = 0;
    int itemTypes_weapons = 0; // flags
    int itemTypes_droppable = 0;
    int itemTypes_axe = 0;
    Object* AnimEventsManager = nullptr; // System.Type
    Method<void(Object*)> AnimEventsManager_enableWeapon;
    Method<void(Object*)> AnimEventsManager_disableWeapon;
    Method<void(Object*)> AnimEventsManager_MeleeSwingAudio;
    Method<void(Object*)> MeleeWeaponController_Update;
    Method<void(Object*, int)> MeleeWeaponController_OnSwingWeapon;
    int melee_weaponInfo = 0;
    Method<void(Object*, Object*)> WeaponInfo_OnTriggerEnter;
    Method<void(Object*, il2cpp::String*)> WeaponInfo_PlaySurfaceHitAudio;
    Method<void(Object*, Object*)> WeaponInfo_PlayArmourHitAudio;
    Method<void(Object*)> WeaponInfo_PlayHitFleshAudio;

    // Weapons that shoot or are thrown
    Method<void(Object*)> RangedWeaponController_UpdateLocalPlayer;
    Method<Object*(Object*)> RangedWeaponController_GetRangedWeapon;
    Method<void(Object*, Object*, bool)> RangedWeaponController_ReloadAmmo; // the weapon, only one round
    Method<void(Object*, bool)> RangedWeaponController_SetIsReloading;
    Method<void(Object*)> RangedWeaponController_TriggerFireWeapon;
    Method<void(Object*, il2cpp::String*)> AnimationSounds_play;
    Method<void*(il2cpp::String*, Object*)> Sounds_playAt; // returns a structure of one pointer
    Method<void(Object*)> RangedWeaponController_OnAmmoSpent;
    Method<void(Object*)> BowWeaponController_OnAmmoSpent;
    Method<void(Object*, void*)> RangedWeaponController_OnReloadAction; // takes a structure, only to be hooked
    Method<bool(Object*)> Ammo_IsAvailableInInventory;
    Method<Object*(Object*)> RangedWeapon_GetProjectileTransform;
    Method<Object*(Object*)> RangedWeapon_GetProjectileVisualTransform;
    Method<void(Object*, Quat)> RangedWeapon_ShootInternal;
    Method<void(Object*, Vec3, Object*, Vec3)> RangedWeapon_Throw;
    // What offers the things in front of the player to be taken.
    Method<void(Object*)> Grabber_Update;
    Method<void(Object*, Object*)> Grabber_OnTriggerStay;
    Method<float(Object*, Object*)> Grabber_CalculateTargetScore;
    int grabber_layer = 0, grabber_collider = 0;
    Method<void(Object*, Vec3, Vec3)> RangedWeapon_SimulateTrajectory; // returns a structure, only to be hooked
    int rangedController_constraint = 0, rangedController_charging = 0, rangedController_mustAim = 0;
    int rangedController_fireDelay = 0, rangedController_sinceShot = 0, rangedController_unequipping = 0;
    int constraint_hasDefaults = 0, constraint_position = 0, constraint_rotation = 0; // ProjectileTransformConstraint
    int ranged_ammo = 0, ammo_count = 0, ammo_capacity = 0;
    Throwable throwables[6];
    int ranged_isLocalPlayer = 0, ranged_controller = 0, ranged_trajectoryOffsetData = 0;
    int ranged_trajectoryPath = 0;
    void (*LineRenderer_set_startWidth)(Object*, float) = nullptr;
    void (*LineRenderer_set_endWidth)(Object*, float) = nullptr;
    int trajectoryOffset_arcAngle = 0;
    int weapon_physicalSpawnPoint = 0;

    // The character
    Method<Object*()> LocalPlayer_get_GameObject;
    Method<Object*()> LocalPlayer_get_MainCam;
    Method<Vec3()> LocalPlayer_GetSteadyCamPos;
    Method<Object*()> ActiveWorldLocation_get_Transform;
    Method<void(Object*)> ConstructionManager_LastUpdate, PlayerStructurePlaceAction_LateUpdate;
    int structurePlace_active = 0, structurePlace_operation = 0, structurePlace_multiple = 0;
    Method<Object*()> LocalPlayer_get_InventoryCam;
    Method<Object*()> LocalPlayer_get_FpCharacter;
    Method<Object*()> LocalPlayer_get_MainRotator;
    Method<Object*()> LocalPlayer_get_CamRotator;
    // System.Type objects, for looking components up.
    Object* CameraMouseEvents = nullptr;
    Object* BipedIK = nullptr;
    Object* Renderer = nullptr;
    Object* InventoryCursorController = nullptr;
    Object* LayoutItemCursorSnapping = nullptr;
    Object* HDAdditionalCameraData = nullptr;
    Method<void(Object*, bool)> FirstPersonCharacter_SetRunning;
    Method<bool(Object*)> FirstPersonCharacter_CanCrouch;
    Method<void(Object*)> FirstPersonCharacter_StandUp;
    int character_shouldCrouch = 0, character_crouching = 0, character_noRoomToStand = 0;
    Method<void(Object*)> SolverManager_LateUpdate;
    Method<void(Object*, float)> PlayerAnimatorControl_UpdateCameraAngleParams, PlayerAnimatorControl_TrackNodding;
    Method<bool(Object*)> PlayerAnimatorControl_get_IsSwimming;
    int animatorControl_isNetworkPlayer = 0;
    int biped_solvers = 0, biped_references = 0;
    int solvers_leftHand = 0, solvers_rightHand = 0;
    int references_pelvis = 0, references_leftUpperArm = 0, references_rightUpperArm = 0, references_rightHand = 0, references_rightForearm = 0,
        references_leftHand = 0, references_leftForearm = 0, references_leftCalf = 0, references_rightCalf = 0;
    int ik_position = 0, ik_positionWeight = 0, ik_rotation = 0, ik_rotationWeight = 0;
    int ik_bendModifier = 0, ik_bendModifierWeight = 0, ik_bendGoal = 0;
    int mouseEvents_layerMask = 0, mouseEvents_range = 0, mouseEvents_holdAngle = 0, mouseEvents_wide = 0, mouseEvents_selected = 0;
    int cursorState_priority = 0, cursorState_enabled = 0;
    int crafting_ingredients = 0, layoutItem_reach = 0;
    int mouseEvents_rayOverride = 0, mouseEvents_rayOverrideVrOnly = 0;

    // HDRP settings of a camera
    int cameraData_clearColorMode = 0;
    int cameraData_volumeLayerMask = 0;
    int cameraData_customRendering = 0;
    int cameraData_frameSettings = 0;     // starts with 128 flags
    int cameraData_frameSettingsMask = 0; // 128 flags

    // HDRP
    Method<void(Object*, void*, Object*)> HDRenderPipeline_Render;
    Method<void(Object*, Object*, bool)> XRLayout_AddCamera;
    Method<void(Object*, Object*, Object*)> XRLayout_AddPass;
    Method<Object*(void*)> XRPass_CreateDefault;
    Method<void(Object*, XRView)> XRPass_AddView;
    Method<void(XRView*, Mat4, Mat4, Rect, Object*, int)> XRView_ctor;

    // Stripped from the managed side of this build, still present in the engine.
    void (*Camera_ResetWorldToCameraMatrix)(Object*) = nullptr;
    void* (*Texture_GetNativeTexturePtr)(Object*) = nullptr;
    // Which way and how far to move the first collider out of the second. Position and rotation of each.
    bool (*Physics_ComputePenetration)(Object*, const Vec3*, const Quat*, Object*, const Vec3*, const Quat*, Vec3*,
                                       float*) = nullptr;

    // UnityEngine.Experimental.Rendering.XRPassCreateInfo: too large and too version dependent to
    // mirror as a struct, so it is written field by field into a buffer.
    int passInfoSize = 0;
    int passInfo_renderTarget = 0;
    int passInfo_renderTargetDesc = 0;
    int passInfo_cullingParameters = 0;
    int passInfo_multipassId = 0;
    int passInfo_cullingPassId = 0;
    int cullingParametersSize = 0;
    int culling_stereoView = 0, culling_stereoProjection = 0;
};

extern Api api;

// Resolves everything above. The engine functions only exist inside the running game, so the offline
// test leaves them out.
bool resolve(bool withEngineFunctions);

// Layout of the few runtime types read directly.
inline bool isAlive(const Object* object) { // UnityEngine.Object.m_CachedPtr
    return object != nullptr && *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(object) + 0x10) != nullptr;
}
inline int listCount(const Object* list) {
    return *reinterpret_cast<const int*>(reinterpret_cast<const uint8_t*>(list) + 0x18);
}
inline Object* listItem(const Object* list, int index) {
    const auto* items = *reinterpret_cast<const uint8_t* const*>(reinterpret_cast<const uint8_t*>(list) + 0x10);
    return reinterpret_cast<Object* const*>(items + 0x20)[index];
}

template <class T>
T& field(Object* object, int offset) {
    return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(object) + offset);
}

inline il2cpp::String* text(const char* value) { return il2cpp::newString(value); }

Object* createTexture(int width, int height, int depthBits);
Object* createCommandBuffer();

} // namespace sonsvr::unity
