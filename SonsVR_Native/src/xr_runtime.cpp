#include "xr_runtime.h"

#include "clock.h"
#include "dark_edges.h"
#include "log.h"
#include "simulator.h"

#include <windows.h>

#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace sonsvr::xr {

namespace {

static_assert(sizeof(XrPosef) + sizeof(XrFovf) == sizeof(Frame::rawEyes[0]));
constexpr size_t kPoseFloats = sizeof(XrPosef) / sizeof(float);

constexpr XrViewConfigurationType kStereo = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
constexpr int64_t kColorFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

XrInstance g_instance = XR_NULL_HANDLE;
XrSystemId g_system = XR_NULL_SYSTEM_ID;
XrSession g_session = XR_NULL_HANDLE;
XrSpace g_localSpace = XR_NULL_HANDLE;
XrSpace g_headSpace = XR_NULL_HANDLE;
XrSpace g_floorSpace = XR_NULL_HANDLE; // its origin lies on the floor; null when the runtime has none
XrViewConfigurationView g_viewConfig[2] = {{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};

struct Eye {
    XrSwapchain swapchain = XR_NULL_HANDLE;
    std::vector<XrSwapchainImageD3D11KHR> images;
    ComPtr<ID3D11Resource> source; // the texture Unity renders into
};
Eye g_eyes[2];
Eye g_panel; // its source is unused, every frame names its own
int g_panelWidth = 0, g_panelHeight = 0;
Eye g_settings; // likewise
unsigned g_settingsVersion = 0;
Eye g_nextEyes[2]; // handed over by prepareResize
int g_nextWidth = 0, g_nextHeight = 0;
int g_width = 0, g_height = 0;

// Controllers.
XrActionSet g_actions = XR_NULL_HANDLE;
XrAction g_aimAction = XR_NULL_HANDLE, g_gripAction = XR_NULL_HANDLE;
XrAction g_triggerAction = XR_NULL_HANDLE, g_squeezeAction = XR_NULL_HANDLE, g_stickAction = XR_NULL_HANDLE;
XrAction g_stickClickAction = XR_NULL_HANDLE, g_primaryAction = XR_NULL_HANDLE, g_secondaryAction = XR_NULL_HANDLE;
XrAction g_menuAction = XR_NULL_HANDLE, g_vibrationAction = XR_NULL_HANDLE;
XrPath g_handPaths[2] = {};
XrSpace g_aimSpaces[2] = {}, g_gripSpaces[2] = {};
XrTime g_lastDisplayTime = 0;
XrTime g_spaceChangeTime = 0; // when the user recentred in the runtime, 0 = nothing pending
XrDuration g_displayPeriod = 0;

// Beams and dot come out of one small picture: the dot on top, a strip that fades with distance below.
constexpr int kBeamPictureWidth = 32, kBeamPictureHeight = 160, kDotSize = 32, kStripTop = 40;
constexpr float kBeamWidth = 0.004f, kDotWidth = 0.022f; // metres
Eye g_beamPicture;

ComPtr<ID3D11Device> g_device;
ComPtr<ID3D11DeviceContext> g_context;

enum class SessionSetup { NotRequested, Pending, Created, Failed };
std::atomic<SessionSetup> g_setup{SessionSetup::NotRequested};
std::atomic<bool> g_running{false};

// Frames travel from the main thread to the render thread, which can lag behind by a frame or two.
constexpr int kFramesInFlight = 4;
Frame g_frames[kFramesInFlight];
unsigned g_frameIndex = 0;

std::mutex g_timingMutex;
double g_gpuTotal = 0, g_submitTotal = 0;
int g_gpuSamples = 0, g_submitSamples = 0;

const char* text(XrResult result) {
    thread_local char buffer[XR_MAX_RESULT_STRING_SIZE];
    if (g_instance == XR_NULL_HANDLE || XR_FAILED(xrResultToString(g_instance, result, buffer))) {
        snprintf(buffer, sizeof(buffer), "XrResult %d", static_cast<int>(result));
    }
    return buffer;
}

// Capped, because some of these calls are made every frame.
bool check(XrResult result, const char* call) {
    if (XR_SUCCEEDED(result)) {
        return true;
    }
    static std::atomic<int> reported{0};
    if (reported++ < 50) {
        LOG_ERROR("%s failed: %s", call, text(result));
    }
    return false;
}

// Measures how long the graphics card spends on a frame, read back a few frames later so that asking
// never stalls it.
class GpuTimer {
public:
    void begin() {
        Slot& slot = slots_[index_];
        if (slot.disjoint == nullptr) {
            const D3D11_QUERY_DESC disjoint{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
            const D3D11_QUERY_DESC stamp{D3D11_QUERY_TIMESTAMP, 0};
            if (FAILED(g_device->CreateQuery(&disjoint, &slot.disjoint)) ||
                FAILED(g_device->CreateQuery(&stamp, &slot.first)) ||
                FAILED(g_device->CreateQuery(&stamp, &slot.last))) {
                slot = {};
                return;
            }
        } else {
            collect(slot);
        }
        g_context->Begin(slot.disjoint.Get());
        g_context->End(slot.first.Get());
        open_ = true;
    }

    void end() {
        if (!open_) {
            return;
        }
        const Slot& slot = slots_[index_];
        g_context->End(slot.last.Get());
        g_context->End(slot.disjoint.Get());
        index_ = (index_ + 1) % kSlots;
        open_ = false;
    }

private:
    struct Slot {
        ComPtr<ID3D11Query> disjoint, first, last;
    };
    static constexpr int kSlots = 6;

    static void collect(const Slot& slot) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT frequency;
        UINT64 first, last;
        constexpr UINT flags = D3D11_ASYNC_GETDATA_DONOTFLUSH;
        if (g_context->GetData(slot.disjoint.Get(), &frequency, sizeof(frequency), flags) != S_OK ||
            g_context->GetData(slot.first.Get(), &first, sizeof(first), flags) != S_OK ||
            g_context->GetData(slot.last.Get(), &last, sizeof(last), flags) != S_OK || frequency.Disjoint) {
            return;
        }
        std::lock_guard lock(g_timingMutex);
        g_gpuTotal += static_cast<double>(last - first) * 1000.0 / static_cast<double>(frequency.Frequency);
        ++g_gpuSamples;
    }

    Slot slots_[kSlots];
    int index_ = 0;
    bool open_ = false;
};
GpuTimer g_gpuTimer;

bool checkAdapter() {
    PFN_xrGetD3D11GraphicsRequirementsKHR getRequirements = nullptr;
    XrGraphicsRequirementsD3D11KHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};
    if (!check(xrGetInstanceProcAddr(g_instance, "xrGetD3D11GraphicsRequirementsKHR",
                                     reinterpret_cast<PFN_xrVoidFunction*>(&getRequirements)),
               "xrGetInstanceProcAddr") ||
        !check(getRequirements(g_instance, g_system, &requirements), "xrGetD3D11GraphicsRequirementsKHR")) {
        return false;
    }

    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC description{};
    if (FAILED(g_device.As(&dxgiDevice)) || FAILED(dxgiDevice->GetAdapter(&adapter)) ||
        FAILED(adapter->GetDesc(&description))) {
        LOG_WARN("Could not read the adapter the game runs on");
        return true;
    }
    if (memcmp(&description.AdapterLuid, &requirements.adapterLuid, sizeof(LUID)) != 0) {
        LOG_ERROR("The headset is on another graphics card than the game ('%ls')", description.Description);
        return false;
    }
    LOG_INFO("Graphics card: %ls, feature level 0x%X", description.Description,
             static_cast<unsigned>(g_device->GetFeatureLevel()));
    return true;
}

bool createSwapchain(Eye& eye, int width, int height) {
    uint32_t count = 0;
    if (!check(xrEnumerateSwapchainFormats(g_session, 0, &count, nullptr), "xrEnumerateSwapchainFormats")) {
        return false;
    }
    std::vector<int64_t> formats(count);
    xrEnumerateSwapchainFormats(g_session, count, &count, formats.data());
    if (std::find(formats.begin(), formats.end(), kColorFormat) == formats.end()) {
        LOG_ERROR("The runtime does not offer R8G8B8A8_UNORM_SRGB swapchains");
        return false;
    }

    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT |
                      XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    info.format = kColorFormat;
    info.sampleCount = 1;
    info.width = static_cast<uint32_t>(width);
    info.height = static_cast<uint32_t>(height);
    info.faceCount = 1;
    info.arraySize = 1;
    info.mipCount = 1;
    if (!check(xrCreateSwapchain(g_session, &info, &eye.swapchain), "xrCreateSwapchain") ||
        !check(xrEnumerateSwapchainImages(eye.swapchain, 0, &count, nullptr), "xrEnumerateSwapchainImages")) {
        return false;
    }
    eye.images.assign(count, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
    return check(xrEnumerateSwapchainImages(eye.swapchain, count, &count,
                                            reinterpret_cast<XrSwapchainImageBaseHeader*>(eye.images.data())),
                 "xrEnumerateSwapchainImages");
}

XrPath path(const char* text) {
    XrPath out = XR_NULL_PATH;
    check(xrStringToPath(g_instance, text, &out), text);
    return out;
}

// Created before the session. A runtime that refuses a controller model is not an error: it picks
// another among those suggested.
bool createActions() {
    XrActionSetCreateInfo set{XR_TYPE_ACTION_SET_CREATE_INFO};
    strcpy_s(set.actionSetName, "game");
    strcpy_s(set.localizedActionSetName, "Game");
    if (!check(xrCreateActionSet(g_instance, &set, &g_actions), "xrCreateActionSet")) {
        return false;
    }
    g_handPaths[0] = path("/user/hand/left");
    g_handPaths[1] = path("/user/hand/right");
    const auto create = [](XrAction& action, const char* name, const char* title, XrActionType type) {
        XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
        strcpy_s(info.actionName, name);
        strcpy_s(info.localizedActionName, title);
        info.actionType = type;
        info.countSubactionPaths = 2;
        info.subactionPaths = g_handPaths;
        return check(xrCreateAction(g_actions, &info, &action), "xrCreateAction");
    };
    if (!create(g_aimAction, "aim", "Pointer", XR_ACTION_TYPE_POSE_INPUT) ||
        !create(g_gripAction, "hand", "Hand", XR_ACTION_TYPE_POSE_INPUT) ||
        !create(g_triggerAction, "trigger", "Trigger", XR_ACTION_TYPE_FLOAT_INPUT) ||
        !create(g_squeezeAction, "grip", "Grip", XR_ACTION_TYPE_FLOAT_INPUT) ||
        !create(g_stickAction, "stick", "Stick", XR_ACTION_TYPE_VECTOR2F_INPUT) ||
        !create(g_stickClickAction, "stick_click", "Stick pressed", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !create(g_primaryAction, "primary", "X or A", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !create(g_secondaryAction, "secondary", "Y or B", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !create(g_menuAction, "menu", "Menu", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !create(g_vibrationAction, "vibration", "Vibration", XR_ACTION_TYPE_VIBRATION_OUTPUT)) {
        return false;
    }

    struct Input {
        XrAction action;
        const char *left, *right; // null when that controller does not have it
    };
    struct Profile {
        const char* name;
        std::vector<Input> inputs;
    };
    const Profile profiles[] = {
        {"oculus/touch_controller",
         {{g_triggerAction, "trigger/value", "trigger/value"},
          {g_squeezeAction, "squeeze/value", "squeeze/value"},
          {g_stickAction, "thumbstick", "thumbstick"},
          {g_stickClickAction, "thumbstick/click", "thumbstick/click"},
          {g_primaryAction, "x/click", "a/click"},
          {g_secondaryAction, "y/click", "b/click"},
          {g_menuAction, "menu/click", nullptr}}},
        {"valve/index_controller",
         {{g_triggerAction, "trigger/value", "trigger/value"},
          {g_squeezeAction, "squeeze/value", "squeeze/value"},
          {g_stickAction, "thumbstick", "thumbstick"},
          {g_stickClickAction, "thumbstick/click", "thumbstick/click"},
          {g_primaryAction, "a/click", "a/click"},
          {g_secondaryAction, "b/click", "b/click"}}},
        {"microsoft/motion_controller",
         {{g_triggerAction, "trigger/value", "trigger/value"},
          {g_squeezeAction, "squeeze/click", "squeeze/click"},
          {g_stickAction, "thumbstick", "thumbstick"},
          {g_stickClickAction, "thumbstick/click", "thumbstick/click"},
          {g_primaryAction, "trackpad/click", "trackpad/click"},
          {g_menuAction, "menu/click", nullptr},
          {g_secondaryAction, nullptr, "menu/click"}}},
        {"htc/vive_controller",
         {{g_triggerAction, "trigger/value", "trigger/value"},
          {g_squeezeAction, "squeeze/click", "squeeze/click"},
          {g_stickAction, "trackpad", "trackpad"},
          {g_stickClickAction, "trackpad/click", "trackpad/click"},
          {g_menuAction, "menu/click", nullptr},
          {g_secondaryAction, nullptr, "menu/click"}}},
        {"khr/simple_controller",
         {{g_triggerAction, "select/click", "select/click"}, {g_menuAction, "menu/click", nullptr}}},
    };
    bool any = false;
    for (const Profile& profile : profiles) {
        std::vector<XrActionSuggestedBinding> bindings;
        const auto bind = [&bindings](XrAction action, const char* hand, const char* input) {
            if (input != nullptr) {
                bindings.push_back({action, path((std::string(hand) + input).c_str())});
            }
        };
        constexpr const char *left = "/user/hand/left/input/", *right = "/user/hand/right/input/";
        for (const char* hand : {left, right}) {
            bind(g_aimAction, hand, "aim/pose");
            bind(g_gripAction, hand, "grip/pose");
        }
        for (const char* hand : {"/user/hand/left/output/", "/user/hand/right/output/"}) {
            bind(g_vibrationAction, hand, "haptic");
        }
        for (const Input& input : profile.inputs) {
            bind(input.action, left, input.left);
            bind(input.action, right, input.right);
        }
        XrInteractionProfileSuggestedBinding suggestion{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        suggestion.interactionProfile = path((std::string("/interaction_profiles/") + profile.name).c_str());
        suggestion.countSuggestedBindings = static_cast<uint32_t>(bindings.size());
        suggestion.suggestedBindings = bindings.data();
        any |= check(xrSuggestInteractionProfileBindings(g_instance, &suggestion), profile.name);
    }
    return any;
}

bool attachActions() {
    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets = 1;
    attach.actionSets = &g_actions;
    if (!check(xrAttachSessionActionSets(g_session, &attach), "xrAttachSessionActionSets")) {
        return false;
    }
    for (int i = 0; i < 2; ++i) {
        XrActionSpaceCreateInfo space{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        space.action = g_aimAction;
        space.subactionPath = g_handPaths[i];
        space.poseInActionSpace.orientation.w = 1.0f;
        if (!check(xrCreateActionSpace(g_session, &space, &g_aimSpaces[i]), "xrCreateActionSpace")) {
            return false;
        }
        space.action = g_gripAction;
        if (!check(xrCreateActionSpace(g_session, &space, &g_gripSpaces[i]), "xrCreateActionSpace")) {
            return false;
        }
    }
    return true;
}

bool createBeamPicture() {
    if (!createSwapchain(g_beamPicture, kBeamPictureWidth, kBeamPictureHeight)) {
        return false;
    }
    std::vector<uint32_t> pixels(static_cast<size_t>(kBeamPictureWidth * kBeamPictureHeight));
    const auto white = [](float alpha) { // colour multiplied by alpha, like the interface
        const auto v = static_cast<uint32_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
        return v * 0x01010101u;
    };
    for (int y = 0; y < kBeamPictureHeight; ++y) {
        for (int x = 0; x < kBeamPictureWidth; ++x) {
            float alpha = 0;
            if (y < kDotSize) {
                const float centre = (kDotSize - 1) * 0.5f;
                const float dx = static_cast<float>(x) - centre, dy = static_cast<float>(y) - centre;
                alpha = centre - 1.0f - std::sqrt(dx * dx + dy * dy);
            } else if (y >= kStripTop) {
                // The top row is the far end.
                alpha = 0.15f + 0.65f * static_cast<float>(y - kStripTop) /
                                    static_cast<float>(kBeamPictureHeight - 1 - kStripTop);
            }
            pixels[static_cast<size_t>(y * kBeamPictureWidth + x)] = white(alpha);
        }
    }
    // Shown for the whole session from this one release.
    uint32_t index = 0;
    const XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = XR_INFINITE_DURATION;
    const XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    if (!check(xrAcquireSwapchainImage(g_beamPicture.swapchain, &acquire, &index), "xrAcquireSwapchainImage") ||
        !check(xrWaitSwapchainImage(g_beamPicture.swapchain, &wait), "xrWaitSwapchainImage")) {
        return false;
    }
    g_context->UpdateSubresource(g_beamPicture.images[index].texture, 0, nullptr, pixels.data(),
                                 kBeamPictureWidth * 4, 0);
    return check(xrReleaseSwapchainImage(g_beamPicture.swapchain, &release), "xrReleaseSwapchainImage");
}

Pose fromXr(const XrPosef& p) {
    return {positionFromXr(p.position.x, p.position.y, p.position.z),
            rotationFromXr(p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w)};
}

bool locate(XrSpace space, XrTime time, Pose& out, Vec3* velocity = nullptr, Vec3* turning = nullptr) {
    XrSpaceVelocity speed{XR_TYPE_SPACE_VELOCITY};
    XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
    location.next = velocity != nullptr ? &speed : nullptr;
    constexpr XrSpaceLocationFlags needed =
        XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    if (!check(xrLocateSpace(space, g_localSpace, time, &location), "xrLocateSpace") ||
        (location.locationFlags & needed) != needed) {
        return false;
    }
    out = fromXr(location.pose);
    if (velocity != nullptr && (speed.velocityFlags & XR_SPACE_VELOCITY_LINEAR_VALID_BIT) != 0) {
        const XrVector3f& v = speed.linearVelocity;
        *velocity = positionFromXr(v.x, v.y, v.z);
    }
    if (turning != nullptr && (speed.velocityFlags & XR_SPACE_VELOCITY_ANGULAR_VALID_BIT) != 0) {
        const XrVector3f& w = speed.angularVelocity;
        *turning = {-w.x, -w.y, w.z}; // the mirrored axis reverses the sense of rotation too
    }
    return true;
}

// The aim pose decides whether a controller is there at all.
void locateHands(Frame& frame, XrTime time) {
    if (g_aimSpaces[0] == XR_NULL_HANDLE || g_aimSpaces[1] == XR_NULL_HANDLE) {
        return;
    }
    for (int i = 0; i < 2; ++i) {
        XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
        get.action = g_aimAction;
        get.subactionPath = g_handPaths[i];
        XrActionStatePose state{XR_TYPE_ACTION_STATE_POSE};
        Hand& hand = frame.hands[i];
        if (!check(xrGetActionStatePose(g_session, &get, &state), "xrGetActionStatePose") || !state.isActive ||
            !locate(g_aimSpaces[i], time, hand.aim)) {
            continue;
        }
        hand.valid = locate(g_gripSpaces[i], time, hand.grip, &hand.velocity, &hand.turning);
    }
}

void readButtons(Frame& frame) {
    if (g_aimSpaces[0] == XR_NULL_HANDLE || g_aimSpaces[1] == XR_NULL_HANDLE) {
        return;
    }
    const auto number = [](XrAction action, int hand) {
        XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
        get.action = action;
        get.subactionPath = g_handPaths[hand];
        XrActionStateFloat state{XR_TYPE_ACTION_STATE_FLOAT};
        return check(xrGetActionStateFloat(g_session, &get, &state), "xrGetActionStateFloat") && state.isActive
                   ? state.currentState
                   : 0.0f;
    };
    const auto button = [](XrAction action, int hand) {
        XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
        get.action = action;
        get.subactionPath = g_handPaths[hand];
        XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};
        return check(xrGetActionStateBoolean(g_session, &get, &state), "xrGetActionStateBoolean") &&
               state.isActive && state.currentState;
    };
    static bool seen[2] = {};
    for (int i = 0; i < 2; ++i) {
        Hand& hand = frame.hands[i];
        hand.trigger = number(g_triggerAction, i);
        hand.squeeze = number(g_squeezeAction, i);
        hand.stickClick = button(g_stickClickAction, i);
        hand.primary = button(g_primaryAction, i);
        hand.secondary = button(g_secondaryAction, i);
        hand.menu = button(g_menuAction, i);
        XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
        get.action = g_stickAction;
        get.subactionPath = g_handPaths[i];
        XrActionStateVector2f stick{XR_TYPE_ACTION_STATE_VECTOR2F};
        if (check(xrGetActionStateVector2f(g_session, &get, &stick), "xrGetActionStateVector2f") && stick.isActive) {
            hand.stick = {stick.currentState.x, stick.currentState.y};
        }
        if (hand.valid && !seen[i]) {
            seen[i] = true;
            XrInteractionProfileState profile{XR_TYPE_INTERACTION_PROFILE_STATE};
            char name[XR_MAX_PATH_LENGTH] = "unknown";
            uint32_t length = 0;
            if (XR_SUCCEEDED(xrGetCurrentInteractionProfile(g_session, g_handPaths[i], &profile)) &&
                profile.interactionProfile != XR_NULL_PATH) {
                xrPathToString(g_instance, profile.interactionProfile, sizeof(name), &length, name);
            }
            LOG_INFO("%s controller tracked: %s", i == 0 ? "Left" : "Right", name);
        }
    }
}

// Without focus, while the menu of the headset is open for example, the controllers are not ours: the
// runtime then reports every action as inactive.
void syncActions() {
    if (g_aimSpaces[0] == XR_NULL_HANDLE) {
        return;
    }
    const XrActiveActionSet active{g_actions, XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &active;
    check(xrSyncActions(g_session, &sync), "xrSyncActions");
}

bool createSession() {
    g_eyes[0].source->GetDevice(&g_device);
    g_device->GetImmediateContext(&g_context);
    if (!checkAdapter()) {
        return false;
    }

    XrGraphicsBindingD3D11KHR binding{XR_TYPE_GRAPHICS_BINDING_D3D11_KHR};
    binding.device = g_device.Get();
    XrSessionCreateInfo info{XR_TYPE_SESSION_CREATE_INFO};
    info.next = &binding;
    info.systemId = g_system;
    if (!check(xrCreateSession(g_instance, &info, &g_session), "xrCreateSession")) {
        return false;
    }

    XrReferenceSpaceCreateInfo space{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    space.poseInReferenceSpace.orientation.w = 1.0f;
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    if (!check(xrCreateReferenceSpace(g_session, &space, &g_localSpace), "xrCreateReferenceSpace(LOCAL)")) {
        return false;
    }
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    if (!check(xrCreateReferenceSpace(g_session, &space, &g_headSpace), "xrCreateReferenceSpace(VIEW)")) {
        return false;
    }
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE;
    if (!check(xrCreateReferenceSpace(g_session, &space, &g_floorSpace), "xrCreateReferenceSpace(STAGE)")) {
        g_floorSpace = XR_NULL_HANDLE;
        LOG_WARN("The height of the floor is not known");
    }
    if (!createSwapchain(g_eyes[0], g_width, g_height) || !createSwapchain(g_eyes[1], g_width, g_height)) {
        return false;
    }
    // Without controllers the menus can still be used with the mouse.
    if (g_actions == XR_NULL_HANDLE || !attachActions() || !createBeamPicture()) {
        LOG_WARN("No pointing with the controllers in this session");
        g_aimSpaces[0] = g_aimSpaces[1] = XR_NULL_HANDLE;
    }
    LOG_INFO("OpenXR session created, %zu images of %dx%d per eye", g_eyes[0].images.size(), g_width, g_height);
    return true;
}

// Draws an arrow by writing its opaque pixels, row by row. The cursor of Windows is painted by the
// desktop and is in no texture, so without this there is nothing to aim with in the headset.
void drawCursor(ID3D11Resource* target, const Panel& panel) {
    static const char* const kArrow[] = {
        "X           ", "XX          ", "X.X         ", "X..X        ", "X...X       ", "X....X      ",
        "X.....X     ", "X......X    ", "X.......X   ", "X........X  ", "X.........X ", "X......XXXXX",
        "X...X..X    ", "X..XX..X    ", "X.X  X..X   ", "XX   X..X   ", "X     X..X  ", "      X..X  ",
        "       XX   ",
    };
    constexpr int kRows = static_cast<int>(std::size(kArrow));
    const int scale = std::max(1, panel.height / 540);
    static std::vector<uint32_t> pixels;
    for (int row = 0; row < kRows * scale; ++row) {
        const char* line = kArrow[row / scale];
        const int y = panel.cursorY + row;
        if (y < 0 || y >= panel.height) {
            continue;
        }
        for (int start = 0; line[start] != '\0';) {
            if (line[start] == ' ') {
                ++start;
                continue;
            }
            int end = start;
            pixels.clear();
            while (line[end] != '\0' && line[end] != ' ') {
                pixels.insert(pixels.end(), static_cast<size_t>(scale), line[end] == 'X' ? 0xFF000000u : 0xFFFFFFFFu);
                ++end;
            }
            const int left = panel.cursorX + start * scale;
            const int right = std::min(panel.cursorX + end * scale, panel.width);
            if (left >= 0 && left < right) {
                const D3D11_BOX box{static_cast<UINT>(left), static_cast<UINT>(y), 0, static_cast<UINT>(right),
                                    static_cast<UINT>(y + 1), 1};
                g_context->UpdateSubresource(target, 0, &box, pixels.data(), 0, 0);
            }
            start = end;
        }
    }
}

bool copyEye(Eye& eye, const Panel* panel = nullptr, const EyeView* view = nullptr, float darkness = 0) {
    uint32_t index = 0;
    const XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (!check(xrAcquireSwapchainImage(eye.swapchain, &acquire, &index), "xrAcquireSwapchainImage")) {
        return false;
    }
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = XR_INFINITE_DURATION;
    const bool ready = check(xrWaitSwapchainImage(eye.swapchain, &wait), "xrWaitSwapchainImage");
    if (ready) {
        g_context->CopySubresourceRegion(eye.images[index].texture, 0, 0, 0, 0, panel != nullptr ? panel->texture : eye.source.Get(), 0,
                                         nullptr);
        if (panel != nullptr && panel->cursorX >= 0) {
            drawCursor(eye.images[index].texture, *panel);
        }
        if (view != nullptr) {
            dark_edges::draw(g_context.Get(), eye.images[index].texture, *view, darkness);
        }
    }
    const XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    return check(xrReleaseSwapchainImage(eye.swapchain, &release), "xrReleaseSwapchainImage") && ready;
}

XrPosef toXr(const Pose& pose) {
    // The conversion between the two sets of axes is its own inverse.
    const Vec3 p = positionFromXr(pose.position.x, pose.position.y, pose.position.z);
    const Quat q = rotationFromXr(pose.rotation.x, pose.rotation.y, pose.rotation.z, pose.rotation.w);
    return {{q.x, q.y, q.z, q.w}, {p.x, p.y, p.z}};
}

XrCompositionLayerQuad beamLayer(const Pose& pose, float width, float height, bool dot) {
    XrCompositionLayerQuad layer{XR_TYPE_COMPOSITION_LAYER_QUAD};
    layer.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    layer.space = g_localSpace;
    layer.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    layer.subImage.swapchain = g_beamPicture.swapchain;
    layer.subImage.imageRect = dot ? XrRect2Di{{0, 0}, {kDotSize, kDotSize}}
                                   : XrRect2Di{{0, kStripTop}, {kBeamPictureWidth, kBeamPictureHeight - kStripTop}};
    layer.pose = toXr(pose);
    layer.size = {width, height};
    return layer;
}

bool submitPicture(const Picture& picture, XrCompositionLayerQuad& layer) {
    if (picture.pixels == nullptr) {
        return false;
    }
    if (g_settings.swapchain == XR_NULL_HANDLE && !createSwapchain(g_settings, picture.width, picture.height)) {
        return false;
    }
    if (picture.version != g_settingsVersion) {
        uint32_t index = 0;
        const XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wait.timeout = XR_INFINITE_DURATION;
        const XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        if (!check(xrAcquireSwapchainImage(g_settings.swapchain, &acquire, &index), "xrAcquireSwapchainImage")) {
            return false;
        }
        if (check(xrWaitSwapchainImage(g_settings.swapchain, &wait), "xrWaitSwapchainImage")) {
            g_context->UpdateSubresource(g_settings.images[index].texture, 0, nullptr, picture.pixels,
                                         static_cast<UINT>(picture.width) * 4, 0);
            g_settingsVersion = picture.version;
        }
        check(xrReleaseSwapchainImage(g_settings.swapchain, &release), "xrReleaseSwapchainImage");
    }
    layer.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    layer.space = g_localSpace;
    layer.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    layer.subImage.swapchain = g_settings.swapchain;
    layer.subImage.imageRect = {{0, 0}, {picture.width, picture.height}};
    layer.pose = toXr(picture.pose);
    layer.size = {picture.widthMetres,
                  picture.widthMetres * static_cast<float>(picture.height) / static_cast<float>(picture.width)};
    return true;
}

// Copies the interface into its own swapchain, which follows the resolution of the game.
bool submitPanel(const Panel& panel, XrCompositionLayerQuad& layer) {
    if (panel.texture == nullptr) {
        return false;
    }
    if (panel.width != g_panelWidth || panel.height != g_panelHeight) {
        if (g_panel.swapchain != XR_NULL_HANDLE) {
            check(xrDestroySwapchain(g_panel.swapchain), "xrDestroySwapchain");
        }
        g_panel = {};
        g_panelWidth = panel.width;
        g_panelHeight = panel.height;
        if (!createSwapchain(g_panel, panel.width, panel.height)) {
            g_panel.swapchain = XR_NULL_HANDLE;
            return false;
        }
        LOG_INFO("Interface panel: %dx%d", panel.width, panel.height);
    }
    if (g_panel.swapchain == XR_NULL_HANDLE || !copyEye(g_panel, &panel)) {
        return false;
    }
    // Interface shaders write colours already multiplied by their alpha, which is what OpenXR expects.
    layer.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    layer.space = panel.headLocked ? g_headSpace : g_localSpace;
    layer.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    layer.subImage.swapchain = g_panel.swapchain;
    layer.subImage.imageRect = {{0, 0}, {panel.width, panel.height}};
    layer.pose = toXr(panel.pose);
    layer.size = {panel.widthMetres,
                  panel.widthMetres * static_cast<float>(panel.height) / static_cast<float>(panel.width)};
    return true;
}

void resizeEyes() {
    for (int i = 0; i < 2; ++i) {
        check(xrDestroySwapchain(g_eyes[i].swapchain), "xrDestroySwapchain");
        g_eyes[i] = {};
        g_eyes[i].source = g_nextEyes[i].source;
        g_nextEyes[i].source.Reset();
    }
    g_width = g_nextWidth;
    g_height = g_nextHeight;
    if (createSwapchain(g_eyes[0], g_width, g_height) && createSwapchain(g_eyes[1], g_width, g_height)) {
        LOG_INFO("Eyes are now %dx%d", g_width, g_height);
    }
}

// Developer aid: writes a texture to a file in the current directory.
void saveTexture(const SavedTexture& saved) {
    ComPtr<ID3D11Texture2D> source, staging;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (saved.texture == nullptr || FAILED(saved.texture->QueryInterface(IID_PPV_ARGS(&source)))) {
        return;
    }
    source->GetDevice(&device);
    device->GetImmediateContext(&context);
    dark_edges::draw(context.Get(), source.Get(), saved.eye, saved.darkness);
    D3D11_TEXTURE2D_DESC description;
    source->GetDesc(&description);
    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.MiscFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(device->CreateTexture2D(&description, nullptr, &staging))) {
        return;
    }
    context->CopyResource(staging.Get(), source.Get());
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return;
    }
    FILE* file = nullptr;
    if (fopen_s(&file, saved.path, "wb") == 0) {
        const int width = static_cast<int>(description.Width), height = static_cast<int>(description.Height);
        BITMAPINFOHEADER info{sizeof(info), width, -height, 1, 32, BI_RGB};
        BITMAPFILEHEADER header{0x4D42, 0, 0, 0, sizeof(header) + sizeof(info)};
        header.bfSize = header.bfOffBits + static_cast<DWORD>(width * height * 4);
        fwrite(&header, sizeof(header), 1, file);
        fwrite(&info, sizeof(info), 1, file);
        std::vector<uint8_t> row(static_cast<size_t>(width) * 4);
        for (int y = 0; y < height; ++y) {
            memcpy(row.data(), static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                   row.size());
            for (size_t x = 0; x < row.size(); x += 4) {
                std::swap(row[x], row[x + 2]);
            }
            fwrite(row.data(), 1, row.size(), file);
        }
        fclose(file);
        LOG_INFO("Saved %s", saved.path);
    }
    context->Unmap(staging.Get(), 0);
}

void beginFrame() {
    const XrFrameBeginInfo info{XR_TYPE_FRAME_BEGIN_INFO};
    check(xrBeginFrame(g_session, &info), "xrBeginFrame");
    g_gpuTimer.begin();
}

void endFrame(const Frame& frame) {
    g_gpuTimer.end();
    const double started = nowMs();

    XrCompositionLayerProjectionView views[2] = {{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},
                                                 {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space = g_localSpace;
    layer.viewCount = 2;
    layer.views = views;
    XrCompositionLayerQuad panelLayer{XR_TYPE_COMPOSITION_LAYER_QUAD};
    XrCompositionLayerQuad settingsLayer{XR_TYPE_COMPOSITION_LAYER_QUAD};
    const XrCompositionLayerBaseHeader* layers[6];
    XrCompositionLayerQuad pointers[3];
    uint32_t pointerCount = 0;
    uint32_t layerCount = 0;

    bool haveImages = frame.shouldRender && frame.rendered;
    for (int i = 0; i < 2 && haveImages; ++i) {
        haveImages = copyEye(g_eyes[i], nullptr, &frame.eyes[i], frame.darkness);
        memcpy(&views[i].pose, frame.rawEyes[i], sizeof(XrPosef));
        memcpy(&views[i].fov, frame.rawEyes[i] + kPoseFloats, sizeof(XrFovf));
        views[i].subImage.swapchain = g_eyes[i].swapchain;
        views[i].subImage.imageRect = {{0, 0}, {g_width, g_height}};
    }

    if (haveImages) {
        layers[layerCount++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
    }
    if (frame.shouldRender && submitPanel(frame.panel, panelLayer)) {
        layers[layerCount++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&panelLayer);
    }
    if (frame.shouldRender && submitPicture(frame.settings, settingsLayer)) {
        layers[layerCount++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&settingsLayer);
    }
    if (frame.shouldRender && g_aimSpaces[0] != XR_NULL_HANDLE) {
        for (const Beam& beam : frame.pointers.beams) {
            if (beam.visible) {
                pointers[pointerCount++] = beamLayer(stripFacing(beam.from, beam.to, frame.head.position), kBeamWidth,
                                                     length(beam.to - beam.from), false);
            }
        }
        if (frame.pointers.dotVisible) {
            pointers[pointerCount++] = beamLayer(frame.pointers.dot, kDotWidth, kDotWidth, true);
        }
        for (uint32_t i = 0; i < pointerCount; ++i) {
            layers[layerCount++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&pointers[i]);
        }
    }

    XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
    info.displayTime = frame.displayTime;
    info.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    info.layerCount = layerCount;
    info.layers = layerCount != 0 ? layers : nullptr;
    check(xrEndFrame(g_session, &info), "xrEndFrame");

    std::lock_guard lock(g_timingMutex);
    g_submitTotal += nowMs() - started;
    ++g_submitSamples;
}

void onSessionState(XrSessionState state) {
    LOG_INFO("OpenXR session state %d", static_cast<int>(state));
    if (state == XR_SESSION_STATE_READY) {
        XrSessionBeginInfo info{XR_TYPE_SESSION_BEGIN_INFO};
        info.primaryViewConfigurationType = kStereo;
        g_running = check(xrBeginSession(g_session, &info), "xrBeginSession");
    } else if (state == XR_SESSION_STATE_STOPPING) {
        g_running = false;
        check(xrEndSession(g_session), "xrEndSession");
    } else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) {
        g_running = false;
    }
}

} // namespace

bool start() {
    const char* extensions[] = {XR_KHR_D3D11_ENABLE_EXTENSION_NAME};
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy_s(info.applicationInfo.applicationName, "Sons Of The Forest VR");
    strcpy_s(info.applicationInfo.engineName, "Unity");
    info.applicationInfo.applicationVersion = 1;
    info.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    info.enabledExtensionCount = 1;
    info.enabledExtensionNames = extensions;
    if (!check(xrCreateInstance(&info, &g_instance), "xrCreateInstance")) {
        g_instance = XR_NULL_HANDLE;
        return false;
    }

    XrInstanceProperties properties{XR_TYPE_INSTANCE_PROPERTIES};
    xrGetInstanceProperties(g_instance, &properties);
    LOG_INFO("OpenXR runtime: %s %u.%u.%u", properties.runtimeName,
             static_cast<unsigned>(XR_VERSION_MAJOR(properties.runtimeVersion)),
             static_cast<unsigned>(XR_VERSION_MINOR(properties.runtimeVersion)),
             static_cast<unsigned>(XR_VERSION_PATCH(properties.runtimeVersion)));

    XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
    systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (!check(xrGetSystem(g_instance, &systemInfo, &g_system), "xrGetSystem")) {
        return false;
    }
    XrSystemProperties system{XR_TYPE_SYSTEM_PROPERTIES};
    xrGetSystemProperties(g_instance, g_system, &system);

    uint32_t count = 0;
    if (!check(xrEnumerateViewConfigurationViews(g_instance, g_system, kStereo, 2, &count, g_viewConfig),
               "xrEnumerateViewConfigurationViews")) {
        return false;
    }
    LOG_INFO("Headset: %s, %ux%u per eye recommended", system.systemName, g_viewConfig[0].recommendedImageRectWidth,
             g_viewConfig[0].recommendedImageRectHeight);
    if (!createActions()) {
        g_actions = XR_NULL_HANDLE;
    }
    return true;
}

void eyeSize(float scaleX, float scaleY, int& width, int& height) {
    const XrViewConfigurationView& view = g_viewConfig[0];
    const auto apply = [](uint32_t wanted, float scale, uint32_t limit) {
        const int scaled = static_cast<int>(static_cast<float>(wanted) * scale + 0.5f) & ~1;
        return std::clamp(scaled, 16, static_cast<int>(limit));
    };
    width = apply(view.recommendedImageRectWidth, scaleX, view.maxImageRectWidth);
    height = apply(view.recommendedImageRectHeight, scaleY, view.maxImageRectHeight);
}

void setEyeTextures(ID3D11Resource* left, ID3D11Resource* right, int width, int height) {
    g_eyes[0].source = left;
    g_eyes[1].source = right;
    g_width = width;
    g_height = height;
}

void prepareResize(ID3D11Resource* left, ID3D11Resource* right, int width, int height) {
    g_nextEyes[0].source = left;
    g_nextEyes[1].source = right;
    g_nextWidth = width;
    g_nextHeight = height;
}

void pollEvents() {
    if (g_setup != SessionSetup::Created) {
        return;
    }
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(g_instance, &event) == XR_SUCCESS) {
        if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            onSessionState(reinterpret_cast<const XrEventDataSessionStateChanged*>(&event)->state);
        } else if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            const auto* change = reinterpret_cast<const XrEventDataReferenceSpaceChangePending*>(&event);
            LOG_INFO("The runtime moves reference space %d", static_cast<int>(change->referenceSpaceType));
            if (change->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_LOCAL) {
                g_spaceChangeTime = std::max<XrTime>(change->changeTime, 1);
            }
        } else if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
            LOG_WARN("The OpenXR runtime is going away");
            g_running = false;
        }
        event = {XR_TYPE_EVENT_DATA_BUFFER};
    }
}

bool sessionRequested() {
    auto expected = SessionSetup::NotRequested;
    return g_setup.compare_exchange_strong(expected, SessionSetup::Pending);
}

bool sessionRunning() {
    return g_running;
}

// Poses from before and after a recentring cannot be compared. The runtime announces it; a turn no neck can
// make between two frames is taken as one too, should the announcement be missing.
static bool spaceMoved(const Pose& head, XrTime time) {
    static Quat last;
    static XrTime lastTime = 0;
    constexpr float kMinimum = 20.0f, kFastest = 2000.0f; // degrees, degrees per second
    const float turned = angleBetween(last, head.rotation) / kDegrees; // the heading alone jumps when looking down
    const double seconds = static_cast<double>(time - lastTime) * 1e-9;
    const bool announced = g_spaceChangeTime != 0 && time >= g_spaceChangeTime;
    const bool jumped = lastTime != 0 && turned > kMinimum && turned > seconds * kFastest;
    last = head.rotation;
    lastTime = time;
    if (announced) {
        g_spaceChangeTime = 0;
    }
    if (announced || jumped) {
        LOG_INFO("Tracking space recentred (%s), head turned by %.0f degrees", announced ? "announced" : "noticed",
                 turned);
    }
    return announced || jumped;
}

Frame* waitFrame(float fovWidth, float fovHeight) {
    XrFrameState state{XR_TYPE_FRAME_STATE};
    const XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
    if (!check(xrWaitFrame(g_session, &wait, &state), "xrWaitFrame")) {
        return nullptr;
    }

    Frame& frame = g_frames[g_frameIndex++ % kFramesInFlight];
    frame = {};
    frame.displayTime = state.predictedDisplayTime;
    g_lastDisplayTime = state.predictedDisplayTime;
    g_displayPeriod = state.predictedDisplayPeriod;
    if (!state.shouldRender) {
        return &frame;
    }

    XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
    locate.viewConfigurationType = kStereo;
    locate.displayTime = state.predictedDisplayTime;
    locate.space = g_localSpace;
    XrViewState viewState{XR_TYPE_VIEW_STATE};
    XrView views[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
    uint32_t count = 0;
    XrSpaceLocation head{XR_TYPE_SPACE_LOCATION};
    if (!check(xrLocateViews(g_session, &locate, &viewState, 2, &count, views), "xrLocateViews") ||
        !check(xrLocateSpace(g_headSpace, g_localSpace, state.predictedDisplayTime, &head), "xrLocateSpace")) {
        return &frame;
    }
    constexpr XrViewStateFlags needed = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT;
    constexpr XrSpaceLocationFlags neededHead =
        XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    if ((viewState.viewStateFlags & needed) != needed || (head.locationFlags & neededHead) != neededHead) {
        return &frame;
    }

    frame.head = fromXr(head.pose);
    frame.recentred = spaceMoved(frame.head, state.predictedDisplayTime);
    for (int i = 0; i < 2; ++i) {
        memcpy(frame.rawEyes[i], &views[i].pose, sizeof(XrPosef));
        frame.eyes[i].pose = inverse(frame.head) * fromXr(views[i].pose);
        // The runtime is told about the narrower view, so nothing is stretched: the edge is just not drawn.
        XrFovf fov = views[i].fov;
        for (float* angle : {&fov.angleLeft, &fov.angleRight}) {
            *angle = std::atan(std::tan(*angle) * fovWidth);
        }
        for (float* angle : {&fov.angleDown, &fov.angleUp}) {
            *angle = std::atan(std::tan(*angle) * fovHeight);
        }
        memcpy(frame.rawEyes[i] + kPoseFloats, &fov, sizeof(XrFovf));
        frame.eyes[i].tangents = {std::tan(fov.angleLeft), std::tan(fov.angleRight), std::tan(fov.angleDown),
                                  std::tan(fov.angleUp)};
    }
    Pose floor;
    if (g_floorSpace != XR_NULL_HANDLE && xr::locate(g_floorSpace, state.predictedDisplayTime, floor)) {
        frame.floorKnown = true;
        frame.floor = floor.position.y;
    }
    syncActions();
    locateHands(frame, state.predictedDisplayTime);
    readButtons(frame);
    frame.shouldRender = true;
    if (simulator::overHeadset()) {
        simulator::overlay(frame);
    }
    return &frame;
}

bool predict(Frame& out) {
    if (!g_running || g_lastDisplayTime == 0) {
        return false;
    }
    const XrTime time = g_lastDisplayTime + g_displayPeriod;
    if (g_spaceChangeTime != 0 && time >= g_spaceChangeTime) {
        return false; // the view has not been realigned yet
    }
    if (!locate(g_headSpace, time, out.head)) {
        return false;
    }
    locateHands(out, time);
    return true;
}

void vibrate(int hand, float strength, float ms) {
    if (simulator::active()) {
        LOG_INFO("Vibration: %s %.2f for %.0f ms", hand == 0 ? "left" : "right", strength, ms);
        return;
    }
    if (!g_running || g_aimSpaces[0] == XR_NULL_HANDLE) {
        return;
    }
    XrHapticVibration vibration{XR_TYPE_HAPTIC_VIBRATION};
    vibration.amplitude = std::clamp(strength, 0.0f, 1.0f);
    vibration.duration = static_cast<XrDuration>(ms * 1e6f);
    vibration.frequency = XR_FREQUENCY_UNSPECIFIED;
    XrHapticActionInfo info{XR_TYPE_HAPTIC_ACTION_INFO};
    info.action = g_vibrationAction;
    info.subactionPath = g_handPaths[hand];
    check(xrApplyHapticFeedback(g_session, &info, reinterpret_cast<const XrHapticBaseHeader*>(&vibration)),
          "xrApplyHapticFeedback");
}

Timings takeTimings() {
    std::lock_guard lock(g_timingMutex);
    const Timings out{g_gpuSamples != 0 ? g_gpuTotal / g_gpuSamples : 0.0,
                      g_submitSamples != 0 ? g_submitTotal / g_submitSamples : 0.0};
    g_gpuTotal = g_submitTotal = 0;
    g_gpuSamples = g_submitSamples = 0;
    return out;
}

void __stdcall onRenderEvent(int event, void* data) {
    switch (event) {
    case kCreateSession:
        g_setup = createSession() ? SessionSetup::Created : SessionSetup::Failed;
        break;
    case kBeginFrame:
        beginFrame();
        break;
    case kEndFrame:
        endFrame(*static_cast<const Frame*>(data));
        break;
    case kSaveTexture:
        saveTexture(*static_cast<const SavedTexture*>(data));
        break;
    case kResizeEyes:
        resizeEyes();
        break;
    default:
        break;
    }
}

} // namespace sonsvr::xr
