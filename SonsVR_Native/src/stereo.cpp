#include "stereo.h"

#include "aim.h"
#include "building.h"
#include "reach.h"
#include "reload.h"
#include "cheats.h"
#include "clock.h"
#include "config.h"
#include "effects.h"
#include "gameplay.h"
#include "haptics.h"
#include "hands.h"
#include "hook.h"
#include "input.h"
#include "inventory.h"
#include "labels.h"
#include "log.h"
#include "panel.h"
#include "player.h"
#include "pointer.h"
#include "settings_panel.h"
#include "simulator.h"
#include "unity.h"
#include "xr_runtime.h"

#include <windows.h>

#include <MinHook.h>
#include <emmintrin.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

// How stereo works here
//
// No camera is added to the scene. HDRP turns every camera it is given into a list of passes
// (XRLayout.AddCamera), one for an ordinary camera. For the camera of the player that step is
// replaced with two passes, one per eye, both belonging to the same camera.
//
// The two passes carry the same culling id, which is what makes HDRP cull the scene for the first one
// and reuse the result for the second. And because the camera no longer has a pass of its own, the
// flat image is not rendered at all: the game window shows a copy of the left eye.

namespace sonsvr::stereo {

namespace {

using il2cpp::MethodInfo;
using il2cpp::Object;
using unity::api;
using unity::isAlive;

using RenderFunction = void (*)(Object*, void*, Object*, const MethodInfo*);
using AddCameraFunction = void (*)(Object*, Object*, bool, const MethodInfo*);
RenderFunction g_originalRender = nullptr;
AddCameraFunction g_originalAddCamera = nullptr;

constexpr int kCameraTypeGame = 1;
constexpr int kInterfaceLayers = (1 << 1) | (1 << 2) | (1 << 5); // TransparentFX, Ignore Raycast, UI
constexpr int kBuiltinCameraTarget = 2;

enum class State { Waiting, Ready, Unavailable };
State g_state = State::Waiting;
bool g_stereoOn = true;

Object* g_eyeTextures[2] = {};
Object* g_commands = nullptr;
int g_width = 0, g_height = 0;

// Only set while the pipeline is rendering a stereo frame; tells the AddCamera hook what to do.
struct Active {
    Object* camera = nullptr;
    xr::Frame* frame = nullptr;
    Pose head; // world space
};
Active g_active;

Object* g_lastCamera = nullptr;
player::View g_view = player::View::Other;

// What the eye textures were made for.
struct EyeSettings {
    float scale = 0, width = 0, height = 0;
    bool operator==(const EyeSettings&) const = default;
};
EyeSettings g_eyeSettings;

// Splits the frame into what the game does, what is waiting for the headset and what is rendering, so
// that a slow frame can be blamed on the right one.
class Profile {
public:
    void add(double enter, double waited, double exit, bool stereo) {
        if (lastExit_ != 0 && stereo == stereo_) {
            frame_ += enter - lastEnter_;
            game_ += enter - lastExit_;
            wait_ += waited;
            render_ += exit - enter - waited;
            ++frames_;
        } else {
            clear();
            stereo_ = stereo;
        }
        lastEnter_ = enter;
        lastExit_ = exit;
        if (frames_ == kInterval) {
            report();
            clear();
        }
    }

private:
    static constexpr int kInterval = 300;

    void report() const {
        const xr::Timings t = xr::takeTimings();
        const double n = frames_;
        LOG_INFO("[profile] %s: frame %.1f ms (%.0f fps) = game %.1f + headset wait %.1f + render %.1f | "
                 "graphics card %.1f ms, submit %.2f ms",
                 stereo_ ? "stereo" : "flat", frame_ / n, 1000.0 * n / frame_, game_ / n, wait_ / n, render_ / n,
                 t.gpuMs, t.submitMs);
    }

    void clear() {
        frame_ = game_ = wait_ = render_ = 0;
        frames_ = 0;
    }

    double lastEnter_ = 0, lastExit_ = 0;
    double frame_ = 0, game_ = 0, wait_ = 0, render_ = 0;
    int frames_ = 0;
    bool stereo_ = false;
};
Profile g_profile;

HWND gameWindow() {
    static HWND window = nullptr;
    if (window == nullptr) {
        EnumThreadWindows(
            GetCurrentThreadId(),
            [](HWND candidate, LPARAM out) -> BOOL {
                if (!IsWindowVisible(candidate)) {
                    return TRUE;
                }
                *reinterpret_cast<HWND*>(out) = candidate;
                return FALSE;
            },
            reinterpret_cast<LPARAM>(&window));
    }
    return window;
}

bool pressed(int key) {
    static bool down[256] = {};
    const bool now = (GetAsyncKeyState(key) & 0x8000) != 0 && GetForegroundWindow() == gameWindow();
    const bool edge = now && !down[key];
    down[key] = now;
    return edge;
}

// Notebook and quick select bag bring a cursor of their own along. The game follows the one with the highest
// priority; when that belongs to the character, it is not a menu that is open. A menu opened with the gamepad
// shows no cursor of Windows, so this is also how it is recognised.
enum class Cursor { None, Bag, Notebook, Menu };
Cursor cursorShown() {
    Object* const player = api.LocalPlayer_get_GameObject();
    Object* const list = api.InputCursorState_GetInstances();
    if (!isAlive(player) || list == nullptr) {
        return Cursor::None;
    }
    constexpr int kListItems = 0x10, kListSize = 0x18;
    const auto* items = unity::field<il2cpp::Array*>(list, kListItems);
    Object* first = nullptr;
    int highest = 0;
    for (int i = 0; i < unity::field<int>(list, kListSize); ++i) {
        Object* state = il2cpp::arrayItem(items, i);
        if (!isAlive(state)) {
            continue;
        }
        const int priority = unity::field<int>(state, api.cursorState_priority);
        if (first == nullptr || priority > highest) {
            first = state;
            highest = priority;
        }
    }
    const bool shown = first != nullptr && unity::field<bool>(first, api.cursorState_enabled);
    static il2cpp::Ref last;
    static Cursor own = Cursor::Menu;
    if (first != last.get()) {
        last.set(first);
        own = Cursor::Menu;
        std::string path;
        for (Object* at = first != nullptr ? api.Component_get_transform(first) : nullptr; isAlive(at);
             at = api.Transform_get_parent(at)) {
            const std::string name = il2cpp::toUtf8(api.Object_get_name(at));
            path = path.empty() ? name : name + "/" + path;
            if (name == "BackpackHeld") {
                own = Cursor::Bag;
            } else if (at == api.GameObject_get_transform(player) && own == Cursor::Menu) {
                own = Cursor::Notebook;
            }
        }
        LOG_INFO("Cursor of %s", first != nullptr ? path.c_str() : "nothing");
    }
    return shown ? own : Cursor::None;
}

// The camera the player is looking through: that of the player or of the backpack when there is one,
// otherwise one that draws the world to the screen, which covers the title screen and cutscenes.
Object* findPlayerCamera(const Object* cameras, player::View& view) {
    Object* const own = api.LocalPlayer_get_MainCam();
    Object* const backpack = api.LocalPlayer_get_InventoryCam();
    Object* fallback = nullptr;
    Object* inventory = nullptr;
    for (int i = 0; i < unity::listCount(cameras); ++i) {
        Object* camera = unity::listItem(cameras, i);
        if (!unity::isAlive(camera) || api.Camera_get_cameraType(camera) != kCameraTypeGame ||
            unity::isAlive(api.Camera_get_targetTexture(camera))) {
            continue;
        }
        if (camera == own) {
            view = player::View::FirstPerson;
            return camera;
        }
        if (camera == backpack) {
            inventory = camera;
        } else if ((api.Camera_get_cullingMask(camera) & ~kInterfaceLayers) != 0 &&
                   (fallback == nullptr || camera == g_lastCamera)) {
            fallback = camera;
        }
    }
    view = inventory != nullptr ? player::View::Inventory : player::View::Other;
    return inventory != nullptr ? inventory : fallback;
}

void issue(xr::RenderEvent event, void* data) {
    api.CommandBuffer_IssuePluginEventAndData(g_commands, reinterpret_cast<void*>(&xr::onRenderEvent), event, data);
}

void flushCommands() {
    api.Graphics_ExecuteCommandBuffer(g_commands);
    api.CommandBuffer_Clear(g_commands);
}

EyeSettings wantedEyes() {
    return {g_config.renderScale, g_config.fovWidth, g_config.fovHeight};
}

// The narrower view is drawn with as many pixels per degree as the full one.
bool createEyes(ID3D11Resource* (&native)[2]) {
    g_eyeSettings = wantedEyes();
    if (simulator::active()) {
        simulator::eyeSize(g_width, g_height);
    } else {
        xr::eyeSize(g_eyeSettings.scale * g_eyeSettings.width, g_eyeSettings.scale * g_eyeSettings.height, g_width,
                    g_height);
    }
    for (int i = 0; i < 2; ++i) {
        g_eyeTextures[i] = unity::createTexture(g_width, g_height, 0);
        native[i] = g_eyeTextures[i] != nullptr
                        ? static_cast<ID3D11Resource*>(api.Texture_GetNativeTexturePtr(g_eyeTextures[i]))
                        : nullptr;
        if (native[i] == nullptr) {
            LOG_ERROR("Eye texture %d could not be created", i);
            return false;
        }
    }
    return true;
}

void setUp() {
    LOG_INFO("Connecting to the OpenXR runtime");
    g_state = State::Unavailable;
    if (!simulator::active() && !xr::start()) {
        LOG_WARN("No headset available: the game runs flat");
        labels::disable();
        return;
    }
    g_commands = unity::createCommandBuffer();
    ID3D11Resource* native[2];
    if (createEyes(native)) {
        xr::setEyeTextures(native[0], native[1], g_width, g_height);
        g_state = State::Ready;
    }
}

// Follows the settings while the game runs. Waits for a slider to be let go: each step would otherwise
// allocate a pair of textures.
void resizeEyes() {
    if (g_eyeSettings == wantedEyes() || settings_panel::dragging() || simulator::active()) {
        return;
    }
    Object* const previous[2] = {g_eyeTextures[0], g_eyeTextures[1]};
    ID3D11Resource* native[2];
    if (!createEyes(native)) {
        g_state = State::Unavailable;
        return;
    }
    xr::prepareResize(native[0], native[1], g_width, g_height);
    issue(xr::kResizeEyes, nullptr);
    flushCommands();
    for (Object* texture : previous) {
        api.Object_Destroy(texture);
    }
}

// Structures of the pipeline are copied with aligned vector instructions, hence the element type.
std::vector<__m128i> zeroedBlock(int bytes) {
    return std::vector<__m128i>(static_cast<size_t>(bytes + 15) / 16, _mm_setzero_si128());
}

// One culling volume that covers both eyes, from the engine's own culling setup so that layers,
// distances and shadow settings of the camera are kept.
bool cullForBothEyes(Object* camera, float nearClip, float farClip, void* parameters) {
    const SharedFrustum shared = combineEyes(g_active.frame->eyes);
    const Pose apex = g_active.head * Pose{{0, 0, -shared.setback}, {}};
    api.Camera_set_worldToCameraMatrix(camera, viewMatrix(apex));
    api.Camera_set_projectionMatrix(camera, projectionMatrix(shared.tangents, nearClip, farClip + shared.setback));
    const bool ok = api.Camera_TryGetCullingParameters(camera, false, parameters);
    api.Camera_ResetProjectionMatrix(camera);
    api.Camera_ResetWorldToCameraMatrix(camera);
    return ok;
}

bool addEyePasses(Object* layout, Object* camera) {
    const xr::Frame& frame = *g_active.frame;
    const float nearClip = api.Camera_get_nearClipPlane(camera);
    const float farClip = api.Camera_get_farClipPlane(camera);

    auto culling = zeroedBlock(api.cullingParametersSize);
    if (!cullForBothEyes(camera, nearClip, farClip, culling.data())) {
        return false;
    }

    for (int eye = 0; eye < 2; ++eye) {
        auto storage = zeroedBlock(api.passInfoSize);
        auto* info = reinterpret_cast<uint8_t*>(storage.data());
        unity::RenderTargetIdentifier target;
        api.RenderTargetIdentifier_fromTexture(&target, g_eyeTextures[eye]);
        const unity::RenderTextureDescriptor descriptor = api.RenderTexture_get_descriptor(g_eyeTextures[eye]);
        const int cullingPassId = g_config.sharedCulling ? 0 : eye;
        memcpy(info + api.passInfo_renderTarget, &target, sizeof(target));
        memcpy(info + api.passInfo_renderTargetDesc, &descriptor, sizeof(descriptor));
        memcpy(info + api.passInfo_cullingParameters, culling.data(), static_cast<size_t>(api.cullingParametersSize));
        // The pipeline takes the planes of the view from these two and nowhere else, and the shaders that
        // tessellate, terrain and water, drop every triangle outside of them. It works relative to the eye
        // but subtracts the position of the camera, hence the eye is put there.
        const Pose eyeInWorld = g_active.head * frame.eyes[eye].pose;
        const Mat4 projection = projectionMatrix(frame.eyes[eye].tangents, nearClip, farClip);
        const Mat4 planesView =
            viewMatrix({api.Transform_get_position(api.Component_get_transform(camera)), eyeInWorld.rotation});
        uint8_t* parameters = info + api.passInfo_cullingParameters;
        memcpy(parameters + api.culling_stereoView, &planesView, sizeof(planesView));
        memcpy(parameters + api.culling_stereoProjection, &projection, sizeof(projection));
        memcpy(info + api.passInfo_multipassId, &eye, sizeof(eye));
        memcpy(info + api.passInfo_cullingPassId, &cullingPassId, sizeof(cullingPassId));
        Object* pass = api.XRPass_CreateDefault(info);

        const Rect viewport{0, 0, static_cast<float>(g_width), static_cast<float>(g_height)};
        unity::XRView view;
        api.XRView_ctor(&view, projection, viewMatrix(eyeInWorld), viewport, nullptr, 0);
        api.XRPass_AddView(pass, view);
        api.XRLayout_AddPass(layout, camera, pass);
    }
    return true;
}

void hookedAddCamera(Object* layout, Object* camera, bool enableXr, const MethodInfo* method) {
    if (g_active.frame != nullptr && camera == g_active.camera && addEyePasses(layout, camera)) {
        g_active.frame->rendered = true;
        return;
    }
    g_originalAddCamera(layout, camera, enableXr, method);
}

// Fills the game window with the middle band of the left eye, as wide as it gets.
void mirrorToDesktop() {
    RECT client{};
    HWND window = gameWindow();
    if (window == nullptr || !GetClientRect(window, &client) || client.right == 0 || client.bottom == 0) {
        return;
    }
    const float eyeAspect = static_cast<float>(g_width) / static_cast<float>(g_height);
    const float windowAspect = static_cast<float>(client.right) / static_cast<float>(client.bottom);
    const float band = std::min(1.0f, eyeAspect / windowAspect);
    const float bottom = (1.0f - band) * 0.5f;
    const Vec2 scale{1.0f, g_config.mirrorFlipY ? -band : band};
    const Vec2 offset{0.0f, g_config.mirrorFlipY ? bottom + band : bottom};

    unity::RenderTargetIdentifier source, screen;
    api.RenderTargetIdentifier_fromTexture(&source, g_eyeTextures[0]);
    api.RenderTargetIdentifier_fromBuiltin(&screen, kBuiltinCameraTarget);
    api.CommandBuffer_Blit(g_commands, source, screen, scale, offset, 0, 0);
}

// Prepares the camera for a stereo frame and puts everything back afterwards, even if the pipeline
// throws out of it.
class FrameScope {
public:
    FrameScope(Object* camera, xr::Frame* frame, const Pose& head)
        : camera_(camera), savedNear_(api.Camera_get_nearClipPlane(camera)), effects_(camera, g_view) {
        api.Camera_set_nearClipPlane(camera, g_config.nearClip);
        g_active = {camera, frame, head};
    }
    ~FrameScope() {
        if (unity::isAlive(camera_)) {
            api.Camera_set_nearClipPlane(camera_, savedNear_);
        }
        g_active = {};
    }
    FrameScope(const FrameScope&) = delete;
    FrameScope& operator=(const FrameScope&) = delete;

private:
    Object* camera_;
    float savedNear_;
    effects::CameraSettings effects_;
};

// Renders the frame with the interface kept out of the eyes, then adds the interface as a panel.
void renderFrame(Object* pipeline, void* context, Object* cameras, const MethodInfo* method, Object* camera,
                 xr::Frame* frame, bool menu, float dt) {
    const panel::PipelineOverlayOff overlay;
    g_originalRender(pipeline, context, cameras, method);
    if (frame->shouldRender && g_config.interfacePanel) {
        panel::capture(context, camera, gameWindow(), frame->panel);
        panel::place(frame->head, menu, frame->panel);
    }
    if (frame->shouldRender) {
        pointer::update(*frame, menu && !settings_panel::isOpen(), dt);
    }
    if (frame->rendered && g_config.desktopMirror) {
        mirrorToDesktop();
        flushCommands();
    }
    if (overlay.wasOn()) {
        panel::drawOnWindow(context, camera);
    }
}

void saveSimulated(const xr::Frame& frame) {
    std::string name;
    if (!simulator::saveWanted(name)) {
        return;
    }
    static xr::SavedTexture saved[2];
    saved[0].texture = static_cast<ID3D11Resource*>(api.Texture_GetNativeTexturePtr(g_eyeTextures[0]));
    saved[0].eye = frame.eyes[0];
    saved[0].darkness = frame.darkness;
    saved[1].texture = frame.panel.texture;
    sprintf_s(saved[0].path, "%s_eye.bmp", name.c_str());
    sprintf_s(saved[1].path, "%s_panel.bmp", name.c_str());
    issue(xr::kSaveTexture, &saved[0]);
    issue(xr::kSaveTexture, &saved[1]);
    flushCommands();
    if (frame.settings.pixels != nullptr) {
        FILE* file = nullptr;
        if (fopen_s(&file, (name + "_settings.rgba").c_str(), "wb") == 0) {
            const size_t count = static_cast<size_t>(frame.settings.width) * static_cast<size_t>(frame.settings.height);
            fwrite(&frame.settings.width, 4, 1, file);
            fwrite(&frame.settings.height, 4, 1, file);
            fwrite(frame.settings.pixels, 4, count, file);
            fclose(file);
        }
    }
    const Pose& head = g_active.head;
    LOG_INFO("Simulator: %s, head in the world %.2f, %.2f, %.2f heading %.0f", name.c_str(), head.position.x,
             head.position.y, head.position.z, yawOf(head.rotation));
}

// `camera` is null while the game loads and nothing draws the world. The headset then shows darkness with
// the loading screen in it rather than freezing on the last image.
void recentre() {
    player::recentre();
    panel::recentre();
    settings_panel::recentre();
}

void renderStereo(Object* pipeline, void* context, Object* cameras, const MethodInfo* method, Object* camera) {
    const double enter = nowMs();
    static double previous = enter;
    const float dt = static_cast<float>(std::clamp(enter - previous, 0.0, 100.0) * 0.001);
    previous = enter;

    const bool simulated = simulator::active();
    static xr::Frame simulatedFrame;
    xr::Frame* frame = &simulatedFrame;
    if (simulated) {
        simulator::fill(simulatedFrame);
    } else {
        resizeEyes();
        frame = xr::waitFrame(g_config.fovWidth, g_config.fovHeight);
    }
    const double waited = nowMs() - enter;
    if (frame == nullptr) {
        g_originalRender(pipeline, context, cameras, method);
        return;
    }
    if (!simulated) {
        issue(xr::kBeginFrame, nullptr);
        flushCommands();
    }

    if (frame->recentred) {
        recentre();
    }
    const Cursor held = g_view == player::View::FirstPerson ? cursorShown() : Cursor::None;
    const bool cursor = held == Cursor::Bag || held == Cursor::Notebook, bag = held == Cursor::Bag;
    const bool menu = camera == nullptr || held == Cursor::Menu ||
                      (g_view != player::View::Inventory && !cursor && panel::menuOpen());
    if (frame->shouldRender) {
        settings_panel::update(*frame, pressed(VK_INSERT));
    }
    if (frame->shouldRender && !menu && !settings_panel::isOpen()) {
        gameplay::update(*frame,
                         bag                                    ? gameplay::Mode::Bag
                         : g_view == player::View::Inventory ? gameplay::Mode::Backpack
                         : cursor                            ? gameplay::Mode::Notebook
                                                             : gameplay::Mode::Play,
                         dt);
    } else {
        gameplay::stop();
        gameplay::menuButtons(*frame, frame->shouldRender && menu && !settings_panel::isOpen());
    }
    labels::update();
    cheats::update();
    haptics::update();

    if (camera != nullptr && frame->shouldRender) {
        const Pose head = player::place(*frame, camera, {g_view, menu, settings_panel::isOpen(), cursor, bag, dt});
        FrameScope scope(camera, frame, head);
        renderFrame(pipeline, context, cameras, method, camera, frame, menu, dt);
        if (simulated) {
            saveSimulated(*frame);
        }
    } else {
        renderFrame(pipeline, context, cameras, method, unity::listItem(cameras, 0), frame, menu, dt);
        if (simulated) {
            saveSimulated(*frame);
        }
    }
    if (!simulated) {
        issue(xr::kEndFrame, frame);
    }
    flushCommands();

    if (g_config.profile) {
        g_profile.add(enter, waited, nowMs(), true);
    }
}

// The headset sets the pace. The game has limits for monitors: the one of its options, others for menus,
// loading and single scenes. It also has a switch to suspend them, but some scenes override that. All of
// them end up in this one function.
using SetFrameRateFunction = void (*)(float, const MethodInfo*);
SetFrameRateFunction g_originalSetFrameRate = nullptr;
bool g_unlimited = false;
float g_wantedFrameRate = -1;

void hookedSetFrameRate(float rate, const MethodInfo* method) {
    g_wantedFrameRate = rate;
    g_originalSetFrameRate(g_unlimited ? -1.0f : rate, method);
}

void liftFrameLimits(bool lift) {
    static int vSync = 0;
    if (lift != g_unlimited) {
        g_unlimited = lift;
        api.DisplaySettings_SetTargetFrameRate(g_wantedFrameRate);
        LOG_INFO("Frame rate limit of the game (%.0f) %s", g_wantedFrameRate, lift ? "lifted" : "back");
        if (!lift) {
            api.QualitySettings_set_vSyncCount(vSync);
        }
    }
    if (lift && api.QualitySettings_get_vSyncCount() != 0) { // comes back with the options of the game
        vSync = api.QualitySettings_get_vSyncCount();
        api.QualitySettings_set_vSyncCount(0);
    }
}

// The engine starts a thread per logical processor. Two views mean twice as many small jobs, and the main
// thread, which everything waits for, spends more time waking up threads than they save it.
void limitWorkers(bool limit) {
    static int current = 0;
    const int wanted = limit ? static_cast<int>(g_config.jobWorkers) : 0;
    if (wanted == current || api.JobsUtility_SetWorkerCount == nullptr || api.JobsUtility_ResetWorkerCount == nullptr) {
        return;
    }
    current = wanted;
    if (wanted > 0) {
        api.JobsUtility_SetWorkerCount(wanted);
    } else {
        api.JobsUtility_ResetWorkerCount();
    }
    LOG_INFO("Worker threads of the engine: %d", api.JobsUtility_get_JobWorkerCount());
}

void changeCamera(Object* camera, player::View view, int count) {
    g_lastCamera = camera;
    g_view = view;
    LOG_INFO("Rendering through '%s', %s (%d cameras this frame)",
             il2cpp::toUtf8(api.Object_get_name(camera)).c_str(),
             view == player::View::FirstPerson ? "the player" : view == player::View::Inventory ? "the backpack"
                                                                                                : "a game camera",
             count);
    effects::remember(camera, view);
    panel::recentre();
}

void hookedRender(Object* pipeline, void* context, Object* cameras, const MethodInfo* method) {
    static bool wasStereo = false;
    if (g_state == State::Unavailable || unity::listCount(cameras) == 0) {
        g_originalRender(pipeline, context, cameras, method);
        return;
    }
    player::View view = player::View::Other;
    Object* camera = findPlayerCamera(cameras, view);
    if (g_state == State::Waiting) {
        if (camera == nullptr) {
            g_originalRender(pipeline, context, cameras, method);
            return;
        }
        setUp();
    }
    if (pressed(VK_F7)) {
        g_stereoOn = !g_stereoOn;
        LOG_INFO("Stereo %s", g_stereoOn ? "on" : "off");
    }
    if (pressed(VK_F8)) {
        recentre();
    }

    if (g_state == State::Ready && !simulator::active()) {
        if (xr::sessionRequested()) {
            issue(xr::kCreateSession, nullptr);
            flushCommands();
        }
        xr::pollEvents();
    }

    const bool stereo = g_state == State::Ready && g_stereoOn && (simulator::active() ? !simulator::flat() : xr::sessionRunning());
    if (stereo) {
        if (camera != nullptr && (camera != g_lastCamera || view != g_view || !wasStereo)) {
            changeCamera(camera, view, unity::listCount(cameras));
            player::bind(camera, view);
        }
        if (!wasStereo) {
            input::keepWithoutFocus(true);
        }
        wasStereo = true;
        liftFrameLimits(true);
        limitWorkers(true);
        renderStereo(pipeline, context, cameras, method, camera);
        return;
    }
    if (wasStereo) {
        wasStereo = false;
        gameplay::stop();
        player::letGo();
        input::keepWithoutFocus(false);
        liftFrameLimits(false);
        limitWorkers(false);
        LOG_INFO("The game is on its own again");
    }
    const double enter = nowMs();
    g_originalRender(pipeline, context, cameras, method);
    if (g_config.profile) {
        g_profile.add(enter, 0, nowMs(), false);
    }
}

} // namespace

bool install() {
    const MH_STATUS status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        LOG_ERROR("MinHook: %s", MH_StatusToString(status));
        return false;
    }
    return player::installHooks() && labels::install() && hands::install() && aim::install() && building::install() && reach::install() && reload::install() && cheats::install() && haptics::install() && inventory::install() &&
           hook("DisplaySettings.SetTargetFrameRate", api.DisplaySettings_SetTargetFrameRate.address(),
                &hookedSetFrameRate, &g_originalSetFrameRate) &&
           hook("XRLayout.AddCamera", api.XRLayout_AddCamera.address(), &hookedAddCamera, &g_originalAddCamera) &&
           hook("HDRenderPipeline.Render", api.HDRenderPipeline_Render.address(), &hookedRender, &g_originalRender);
}

} // namespace sonsvr::stereo
