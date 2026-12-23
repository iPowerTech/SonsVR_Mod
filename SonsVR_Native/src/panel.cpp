#include "panel.h"

#include "config.h"
#include "log.h"

#include <algorithm>

namespace sonsvr::panel {

namespace {

using il2cpp::Object;
using unity::api;

constexpr int kBuiltinCameraTarget = 2;
constexpr int kCursorLocked = 1;

Object* g_commands = nullptr;
Object* g_drawn = nullptr;   // as the engine draws it, bottom row first; has a stencil for UI masks
Object* g_upright = nullptr; // top row first, as the runtime wants it
ID3D11Resource* g_native = nullptr;
int g_width = 0, g_height = 0;

bool g_anchored = false;
bool g_wasMenu = false;
Pose g_anchor; // tracking space

// Follows the resolution of the game. A change of resolution is rare enough that the previous textures
// are simply abandoned rather than tracked until the graphics card is done with them.
bool prepareTextures() {
    const int width = api.Screen_get_width(), height = api.Screen_get_height();
    if (width < 16 || height < 16) {
        return false;
    }
    if (width == g_width && height == g_height) {
        return g_native != nullptr;
    }
    g_width = width;
    g_height = height;
    g_native = nullptr;
    if (g_commands == nullptr) {
        g_commands = unity::createCommandBuffer();
    }
    g_drawn = unity::createTexture(width, height, 24);
    g_upright = unity::createTexture(width, height, 0);
    if (g_drawn != nullptr && g_upright != nullptr) {
        g_native = static_cast<ID3D11Resource*>(api.Texture_GetNativeTexturePtr(g_upright));
    }
    LOG_INFO("Interface texture: %dx%d%s", width, height, g_native != nullptr ? "" : " FAILED");
    return g_native != nullptr;
}

void drawInterface(void* context, Object* camera, const unity::RenderTargetIdentifier& target, bool clear) {
    api.CommandBuffer_SetRenderTarget(g_commands, target);
    if (clear) {
        api.CommandBuffer_ClearRenderTarget(g_commands, true, true, unity::Color{});
    }
    api.Context_ExecuteCommandBuffer(&context, g_commands);
    api.CommandBuffer_Clear(g_commands);
    api.Context_DrawUIOverlay(&context, camera);
    api.Context_Submit(&context);
}

void locateCursor(HWND window, xr::Panel& out) {
    POINT point;
    RECT client;
    if (window == nullptr || api.Cursor_get_lockState() == kCursorLocked || !GetCursorPos(&point) ||
        !ScreenToClient(window, &point) || !GetClientRect(window, &client) || client.right <= 0 ||
        client.bottom <= 0 || !PtInRect(&client, point)) {
        return;
    }
    out.cursorX = point.x * out.width / client.right;
    out.cursorY = point.y * out.height / client.bottom;
}

} // namespace

PipelineOverlayOff::PipelineOverlayOff()
    : features_(api.RenderingFeatures_get_active()), wasOn_(api.RenderingFeatures_get_rendersUIOverlay(features_)) {
    static bool reported = false;
    if (!reported) {
        reported = true;
        LOG_INFO("The interface is normally drawn by the %s", wasOn_ ? "pipeline" : "engine");
    }
    if (wasOn_) {
        api.RenderingFeatures_set_rendersUIOverlay(features_, false);
    }
}

PipelineOverlayOff::~PipelineOverlayOff() {
    if (wasOn_) {
        api.RenderingFeatures_set_rendersUIOverlay(features_, true);
    }
}

void capture(void* context, Object* camera, HWND window, xr::Panel& out) {
    if (!prepareTextures()) {
        return;
    }
    unity::RenderTargetIdentifier drawn, upright;
    api.RenderTargetIdentifier_fromTexture(&drawn, g_drawn);
    api.RenderTargetIdentifier_fromTexture(&upright, g_upright);
    drawInterface(context, camera, drawn, true);
    api.CommandBuffer_Blit(g_commands, drawn, upright, Vec2{1.0f, -1.0f}, Vec2{0.0f, 1.0f}, 0, 0);
    api.Graphics_ExecuteCommandBuffer(g_commands);
    api.CommandBuffer_Clear(g_commands);

    out.texture = g_native;
    out.width = g_width;
    out.height = g_height;
    locateCursor(window, out);
}

void drawOnWindow(void* context, Object* camera) {
    if (g_commands == nullptr) {
        return;
    }
    unity::RenderTargetIdentifier screen;
    api.RenderTargetIdentifier_fromBuiltin(&screen, kBuiltinCameraTarget);
    drawInterface(context, camera, screen, false);
}

void place(const Pose& head, bool menu, xr::Panel& out) {
    if (menu != g_wasMenu) {
        g_wasMenu = menu;
        g_anchored = false;
        LOG_INFO("Interface: %s", menu ? "menu, fixed in the room" : "play, follows the head");
    }
    if (!menu) {
        out.headLocked = true;
        out.pose = {{g_config.hudSideways, g_config.hudHeight, g_config.hudDistance}, {}};
        out.widthMetres = g_config.hudWidth;
        return;
    }
    if (!g_anchored) {
        g_anchored = true;
        const Quat heading = yawOnly(head.rotation);
        g_anchor = {head.position + rotate(heading, {0, 0, g_config.menuDistance}), heading};
    }
    out.pose = g_anchor;
    out.widthMetres = g_config.menuWidth;
}

// The game frees the mouse for its menus and only for them.
bool menuOpen() {
    return api.Cursor_get_visible() || api.Cursor_get_lockState() != kCursorLocked;
}

void recentre() {
    g_anchored = false;
}

} // namespace sonsvr::panel
