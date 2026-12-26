#include "settings_panel.h"

#include "clock.h"
#include "config.h"
#include "haptics.h"
#include "height.h"
#include "log.h"
#include "picture.h"
#include "player.h"
#include "pointer.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iterator>
#include <vector>

namespace sonsvr::settings_panel {

namespace {

constexpr int kWidth = 1600, kTitle = 76, kTabs = 56, kTop = kTitle + kTabs, kRow = 40, kGroup = 46, kFooter = 96, kMargin = 40;
constexpr int kColumnWidth = (kWidth - 3 * kMargin) / 2;
constexpr int kMinusX = 392, kTrackX = 440, kTrackWidth = 200, kPlusX = 650, kButton = 34; // inside a column
constexpr int kSteps = 20;
constexpr int kBuffers = 3; // the render thread may still be reading the previous ones

constexpr COLORREF kBackground = RGB(24, 27, 31), kLine = RGB(58, 64, 72), kText = RGB(232, 234, 237);
constexpr COLORREF kDim = RGB(150, 158, 168), kAccent = RGB(236, 150, 52), kLit = RGB(44, 49, 56);

enum class Part { None, Track, Minus, Plus, Toggle, Measure, Save, Cancel, Tab }; // a tab: its number in `row`
struct Target {
    Part part = Part::None;
    int row = -1;
    bool operator==(const Target&) const = default;
};
struct Row {
    const Setting* setting;
    RECT area;
    int tab;
};
struct Heading {
    const wchar_t* text;
    POINT at;
    int tab;
};

// The page that explains the controllers. The picture has a round icon for each control, six on each side.
constexpr const wchar_t* kTabNames[] = {L"Settings", L"Controllers", L"Cheats"};
constexpr int kSettingsTab = 0, kControllersTab = 1, kCheatsTab = 2, kTabCount = 3, kTabWidth = 240;
constexpr int kPictureWidth = 1100, kPictureHeight = 613, kPictureX = (kWidth - kPictureWidth) / 2;
constexpr int kIconY[6] = {62, 154, 249, 346, 446, 548}; // centres, in the scaled picture
constexpr int kIconsLeft = 148, kIconsRight = 960;       // outer edges of the icons, likewise
struct Use {
    const wchar_t* press;
    const wchar_t* more;
};
// Top to bottom: stick, upper button, lower button, menu, grip, trigger.
constexpr Use kMainUses[6] = {
    {L"Turn. Up: run, down: crouch", L"Click: lighter, hold: ignite"},
    {L"Reload, place", L"Hold: dismantle"},
    {L"Jump", L"Hold: skip a scene"},
    {L"", L""},
    {L"Take, use, open. Weapon: aim", L"Hold: carry, let go: drop"},
    {L"Shoot, throw, use a tool", L""},
};
constexpr Use kOffUses[6] = {
    {L"Walk", L"Click: utility, hold: pause menu"},
    {L"Backpack", L"Hold: quick select bag"},
    {L"Back, drop", L"Hold near a shelter: save"},
    {L"", L""},
    {L"Hold for the combinations below", L""},
    {L"Second action, block", L""},
};
struct Combination {
    const wchar_t *right, *left; // for right- and left-handed players
    const wchar_t* what;
};
constexpr Combination kCombinations[] = {
    {L"R3 + L3", L"R3 + L3", L"This menu"},
    {L"LG + right stick", L"RG + left stick", L"Rotate the piece being built"},
    {L"LG + B", L"RG + Y", L"Third action, zoom of the GPS"},
    {L"RG on the right shoulder", L"LG on the left shoulder", L"Notebook"},
    {L"RG on the left shoulder", L"LG on the right shoulder", L"Radio"},
    {L"LG on the right shoulder", L"RG on the left shoulder", L"GPS"},
    {L"Backpack: trigger", L"Backpack: trigger", L"Hand with the beam: take the item"},
    {L"Backpack: grip", L"Backpack: grip", L"Same hand: open, put on the mat"},
    {L"Backpack: A or X", L"Backpack: A or X", L"Same hand: drop, go back"},
    {L"Quick bag: LG on an item", L"Quick bag: LG on an item", L"Take it"},
    {L"Gun: B, then LG at the belt", L"Gun: Y, then LG at the belt", L"Drop the magazine, take a new one"},
    {L"Gun: LG on slide, bolt, pump", L"Gun: LG on slide, bolt, pump", L"Hold on, pull and push it"},
    {L"Bow: LG on the string", L"Bow: LG on the string", L"Pull back, let go to shoot"},
    {L"Crossbow: LG on the crank", L"Crossbow: LG on the crank", L"Turn it towards you twice"},
    {L"Both hands up fast", L"Both hands up fast", L"Jump"},
    {L"Swing the weapon", L"Swing the weapon", L"Hits what it touches"},
};

int g_tab = kSettingsTab;
std::vector<uint32_t> g_picture;

std::vector<Row> g_rows;
std::vector<Heading> g_headings;
std::vector<float> g_before; // values to go back to
int g_height = 0;
RECT g_save, g_cancel;

HDC g_dc = nullptr;
HFONT g_font = nullptr, g_bold = nullptr, g_titleFont = nullptr, g_largeFont = nullptr;
uint32_t* g_canvas = nullptr;
std::vector<uint32_t> g_buffers[kBuffers];
int g_buffer = 0;
unsigned g_version = 0;

bool g_open = false, g_buttonsDown = false, g_wasClick = false, g_dirty = false;
Target g_hover, g_held;
Pose g_pose;

// Calibrating the height takes the whole panel.
height::Calibration g_calibration;
bool g_measuring = false;
double g_measuringSince = 0;
int g_progress = 0; // percent, as painted

bool g_place = false; // put the panel in front of the head in the next frame

void layOut() {
    size_t count = 0;
    const Setting* all = settings(count);
    int y[3] = {kTop, kTop, kTop}; // the two columns of the settings, then the cheats
    const wchar_t* group[3] = {};
    for (size_t i = 0; i < count; ++i) {
        const Setting& setting = all[i];
        if (setting.label == nullptr) {
            continue;
        }
        const int tab = setting.cheat ? kCheatsTab : kSettingsTab;
        const int c = setting.cheat ? 2 : setting.column;
        const int x = kMargin + setting.column * (kColumnWidth + kMargin);
        if (group[c] == nullptr || wcscmp(group[c], setting.group) != 0) {
            group[c] = setting.group;
            g_headings.push_back({setting.group, {x, y[c] + 12}, tab});
            y[c] += kGroup;
        }
        g_rows.push_back({&setting, {x, y[c], x + kColumnWidth, y[c] + kRow}, tab});
        y[c] += kRow;
    }
    const int combinations = (static_cast<int>(std::size(kCombinations)) + 1) / 2;
    const int bottom = std::max({y[0], y[1], y[2], kTop + 20 + kPictureHeight + 20 + combinations * kRow});
    g_height = bottom + kFooter;
    g_save = {kWidth / 2 - 260, bottom + 24, kWidth / 2 - 20, bottom + 76};
    g_cancel = {kWidth / 2 + 20, bottom + 24, kWidth / 2 + 260, bottom + 76};
}

bool prepare() {
    if (g_dc != nullptr) {
        return true;
    }
    layOut();
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = kWidth;
    info.bmiHeader.biHeight = -g_height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&g_canvas), nullptr, 0);
    if (dc == nullptr || bitmap == nullptr) {
        LOG_ERROR("Could not create the settings panel");
        return false;
    }
    SelectObject(dc, bitmap);
    SetBkMode(dc, TRANSPARENT);
    const auto font = [](int height, int weight) {
        return CreateFontW(-height, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
    };
    g_font = font(24, FW_NORMAL);
    g_bold = font(23, FW_BOLD);
    g_titleFont = font(34, FW_SEMIBOLD);
    g_largeFont = font(46, FW_SEMIBOLD);
    for (auto& buffer : g_buffers) {
        buffer.resize(static_cast<size_t>(kWidth) * static_cast<size_t>(g_height));
    }
    g_dc = dc;
    return true;
}

void fill(RECT area, COLORREF color) {
    SetDCBrushColor(g_dc, color);
    FillRect(g_dc, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void write(const wchar_t* text, RECT area, UINT align, COLORREF color, HFONT font) {
    SelectObject(g_dc, font);
    SetTextColor(g_dc, color);
    DrawTextW(g_dc, text, -1, &area, align | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
}

void button(const wchar_t* text, RECT area, bool lit, HFONT font) {
    fill(area, lit ? kAccent : kLine);
    write(text, area, DT_CENTER, lit ? kBackground : kText, font);
}

RECT part(const Row& row, int x, int width, int height) {
    const LONG top = row.area.top + (kRow - height) / 2;
    return {row.area.left + x, top, row.area.left + x + width, top + height};
}

RECT tabArea(int tab) {
    const int x = kMargin + tab * (kTabWidth + 12);
    return {x, kTitle, x + kTabWidth, kTitle + 44};
}

void paintControllers() {
    fill({0, kTop, kWidth, g_height}, RGB(0, 0, 0));
    if (g_picture.empty()) {
        g_picture = loadPicture(L"CONTROLLERS", kPictureWidth, kPictureHeight);
        g_picture.resize(static_cast<size_t>(kPictureWidth) * kPictureHeight); // black if it is missing
        for (uint32_t& pixel : g_picture) {
            if ((pixel & 0x00f0f0f0u) == 0) {
                pixel = 0; // nearly black, which would show the edge of the picture
            }
        }
    }
    GdiFlush();
    const int top = kTop + 20;
    for (int y = 0; y < kPictureHeight; ++y) {
        std::copy_n(g_picture.begin() + static_cast<ptrdiff_t>(y) * kPictureWidth, kPictureWidth,
                    g_canvas + static_cast<ptrdiff_t>(top + y) * kWidth + kPictureX);
    }
    const auto uses = [top](const Use* list, bool right) {
        for (int i = 0; i < 6; ++i) {
            const Use& use = i == 3 ? (right ? Use{L"SteamVR", L""} : Use{L"Pause menu", L""}) : list[i];
            const int y = top + kIconY[i];
            const int from = right ? kPictureX + kIconsRight + 14 : 16;
            const int to = right ? kWidth - 16 : kPictureX + kIconsLeft - 14;
            const UINT align = right ? DT_LEFT : DT_RIGHT;
            const bool two = use.more[0] != 0;
            write(use.press, {from, two ? y - 32 : y - 16, to, two ? y : y + 16}, align, kText, g_font);
            write(use.more, {from, y, to, y + 32}, align, kDim, g_font);
        }
    };
    uses(g_config.leftHanded ? kMainUses : kOffUses, false);
    uses(g_config.leftHanded ? kOffUses : kMainUses, true);

    const int count = static_cast<int>(std::size(kCombinations)), half = (count + 1) / 2;
    for (int i = 0; i < count; ++i) {
        const Combination& c = kCombinations[i];
        const int x = kMargin + i / half * (kColumnWidth + kMargin), y = top + kPictureHeight + 20 + i % half * kRow;
        write(g_config.leftHanded ? c.left : c.right, {x, y, x + 300, y + kRow}, DT_LEFT, kAccent, g_bold);
        write(c.what, {x + 310, y, x + kColumnWidth, y + kRow}, DT_LEFT, kText, g_font);
    }
}

void paintMeasuring() {
    constexpr int kFigureWidth = 1400, kFigureHeight = 655, kFigureX = (kWidth - kFigureWidth) / 2;
    constexpr int kFigureTop = kTitle + 120;
    static std::vector<uint32_t> figure;
    if (figure.empty()) {
        figure = loadPicture(L"CALIBRATION", kFigureWidth, kFigureHeight);
        figure.resize(static_cast<size_t>(kFigureWidth) * kFigureHeight); // black if it is missing
    }
    fill({0, kTitle, kWidth, g_height}, RGB(0, 0, 0));
    GdiFlush();
    for (int y = 0; y < kFigureHeight; ++y) {
        std::copy_n(figure.begin() + static_cast<ptrdiff_t>(y) * kFigureWidth, kFigureWidth,
                    g_canvas + static_cast<ptrdiff_t>(kFigureTop + y) * kWidth + kFigureX);
    }
    write(L"Look straight ahead and extend both arms at shoulder height", {0, kTitle + 40, kWidth, kTitle + 100}, DT_CENTER, kText,
          g_largeFont);
    const int left = kFigureX + 850, top = kFigureTop + 300;
    write(L"Hold right", {left, top, kWidth - 40, top + 60}, DT_CENTER, kAccent, g_largeFont);
    write(L"thumbstick", {left, top + 60, kWidth - 40, top + 120}, DT_CENTER, kAccent, g_largeFont);

    const int below = kFigureTop + kFigureHeight + 40, middle = kWidth / 2;
    write(g_progress > 0 ? L"Keep it pressed" : L"Sitting or standing, the way you want to play", {0, below, kWidth, below + 60}, DT_CENTER, kAccent, g_largeFont);
    const RECT bar{middle - 400, below + 84, middle + 400, below + 108};
    fill(bar, kLine);
    fill({bar.left, bar.top, bar.left + 8 * g_progress, bar.bottom}, kAccent);
}

void paintSettings();

void paint() {
    fill({0, 0, kWidth, g_height}, kBackground);
    fill({0, 0, kWidth, 4}, kAccent);
    write(L"SonsVR-Mod by AMP Games", {kMargin, 12, kWidth - kMargin, kTitle - 6}, DT_LEFT, kText, g_titleFont);
    write(L"native, " TEXT(__DATE__), {kMargin, 12, kWidth - kMargin, kTitle - 6}, DT_RIGHT, kDim, g_font);
    for (int i = 0; i < kTabCount && !g_measuring; ++i) {
        const RECT area = tabArea(i);
        const bool lit = g_hover == Target{Part::Tab, i};
        fill(area, i == g_tab ? kLit : kBackground);
        write(kTabNames[i], area, DT_CENTER, lit || i == g_tab ? kText : kDim, g_bold);
        fill({area.left, area.bottom - 4, area.right, area.bottom}, i == g_tab ? kAccent : lit ? kDim : kLine);
    }
    if (g_measuring) {
        paintMeasuring();
    } else if (g_tab == kControllersTab) {
        paintControllers();
    } else {
        paintSettings();
    }
    if (!g_measuring) {
        button(L"Save", g_save, g_hover.part == Part::Save, g_bold);
    }
    button(L"Cancel", g_cancel, g_hover.part == Part::Cancel, g_bold);
    GdiFlush();

    // From blue, green, red, nothing to red, green, blue, opaque.
    g_buffer = (g_buffer + 1) % kBuffers;
    std::transform(g_canvas, g_canvas + g_buffers[g_buffer].size(), g_buffers[g_buffer].begin(), [](uint32_t c) {
        return 0xff000000u | (c & 0xff00u) | (c >> 16 & 0xffu) | (c & 0xffu) << 16;
    });
    ++g_version;
}

void paintSettings() {
    for (const Heading& heading : g_headings) {
        if (heading.tab != g_tab) {
            continue;
        }
        write(heading.text, {heading.at.x, heading.at.y, heading.at.x + kColumnWidth, heading.at.y + 30}, DT_LEFT,
              kAccent, g_bold);
        fill({heading.at.x, heading.at.y + 31, heading.at.x + kColumnWidth, heading.at.y + 32}, kLine);
    }
    for (int i = 0; i < static_cast<int>(g_rows.size()); ++i) {
        const Row& row = g_rows[static_cast<size_t>(i)];
        if (row.tab != g_tab) {
            continue;
        }
        const Setting& setting = *row.setting;
        const bool lit = g_hover.row == i && g_hover.part != Part::Tab;
        if (lit) {
            fill(row.area, kLit);
        }
        RECT label = row.area;
        label.left += 8;
        write(setting.label, label, DT_LEFT, kText, g_font);
        if (setting.toggle != nullptr) {
            const RECT box = part(row, kMinusX, 28, 28);
            fill(box, *setting.toggle ? kAccent : kLine);
            fill({box.left + 3, box.top + 3, box.right - 3, box.bottom - 3}, *setting.toggle ? kAccent : kBackground);
            RECT state = row.area;
            state.left += kTrackX;
            write(*setting.toggle ? L"On" : L"Off", state, DT_LEFT, kDim, g_font);
            continue;
        }
        wchar_t value[32];
        if (setting.measured) {
            swprintf_s(value, setting.read() > 0 ? L"%.2f m" : L"not set", setting.read());
            write(value, {row.area.left + 180, row.area.top, row.area.left + kMinusX - 12, row.area.bottom}, DT_RIGHT, kDim,
                  g_font);
            button(L"Calibrate", part(row, kMinusX, kPlusX + kButton - kMinusX, kButton), lit && g_hover.part == Part::Measure,
                   g_bold);
            continue;
        }
        swprintf_s(value, setting.max - setting.min > 10.0f ? L"%.0f" : L"%.2f", setting.read());
        write(value, {row.area.left + 290, row.area.top, row.area.left + kMinusX - 12, row.area.bottom}, DT_RIGHT, kDim,
              g_font);
        button(L"\u2212", part(row, kMinusX, kButton, kButton), lit && g_hover.part == Part::Minus, g_bold);
        button(L"+", part(row, kPlusX, kButton, kButton), lit && g_hover.part == Part::Plus, g_bold);
        const float at = (setting.read() - setting.min) / (setting.max - setting.min);
        const RECT track = part(row, kTrackX, kTrackWidth, 8);
        const LONG knob = track.left + static_cast<LONG>(at * kTrackWidth);
        fill(track, kLine);
        fill({track.left, track.top, knob, track.bottom}, kAccent);
        fill({knob - 6, track.top - 9, knob + 6, track.bottom + 9}, lit && g_hover.part == Part::Track ? kText : kDim);
    }
}

Target targetAt(int x, int y) {
    const POINT at{x, y};
    if (PtInRect(&g_cancel, at)) {
        return {Part::Cancel, -1};
    }
    if (g_measuring) {
        return {};
    }
    if (PtInRect(&g_save, at)) {
        return {Part::Save, -1};
    }
    for (int i = 0; i < kTabCount; ++i) {
        const RECT area = tabArea(i);
        if (PtInRect(&area, at)) {
            return {Part::Tab, i};
        }
    }
    for (int i = 0; i < static_cast<int>(g_rows.size()); ++i) {
        const Row& row = g_rows[static_cast<size_t>(i)];
        if (row.tab != g_tab || !PtInRect(&row.area, at)) {
            continue;
        }
        if (row.setting->toggle != nullptr) {
            return {Part::Toggle, i};
        }
        const int inside = x - row.area.left;
        if (row.setting->measured) {
            return {inside >= kMinusX && inside < kPlusX + kButton ? Part::Measure : Part::None, i};
        }
        if (inside >= kMinusX && inside < kMinusX + kButton) {
            return {Part::Minus, i};
        }
        if (inside >= kPlusX && inside < kPlusX + kButton) {
            return {Part::Plus, i};
        }
        return {inside > kMinusX + kButton && inside < kPlusX ? Part::Track : Part::None, i};
    }
    return {};
}

void open() {
    if (!prepare()) {
        return;
    }
    g_open = true;
    g_dirty = true;
    g_hover = g_held = {};
    g_wasClick = false;
    g_before.clear();
    for (const Row& row : g_rows) {
        g_before.push_back(row.setting->read());
    }
    g_place = true;
    pointer::ignoreHeldTriggers();
    LOG_INFO("Settings opened");
}

void stopMeasuring(const char* why) {
    g_measuring = false;
    g_dirty = true;
    LOG_INFO("Calibration: %s", why);
}

void measure(const xr::Frame& frame) {
    constexpr double kPatienceMs = 60000;
    const bool done = g_calibration.update(frame.hands[1].stickClick, frame.head.position.y - frame.floor, nowMs());
    const int progress = static_cast<int>(g_calibration.progress() * 20) * 5;
    if (done) {
        g_config.headsetHeight = frame.floorKnown ? g_calibration.height() : 0;
        g_config.eyeHeight = kEyesAboveAnchor;
        player::centreHead();
        haptics::both(0.8f, 200);
        g_place = true;
        LOG_INFO("Height calibrated, headset %.2f m above the floor", g_calibration.height());
        stopMeasuring("done");
    } else if (nowMs() - g_measuringSince > kPatienceMs) {
        stopMeasuring("given up");
    } else if (progress != g_progress) {
        g_progress = progress;
        g_dirty = true;
    }
}

void close(bool save) {
    g_open = false;
    g_measuring = false;
    g_held = {};
    if (save) {
        saveConfig();
    } else {
        for (size_t i = 0; i < g_rows.size(); ++i) {
            g_rows[i].setting->write(g_before[i]);
        }
    }
    pointer::ignoreHeldTriggers();
    LOG_INFO("Settings closed, %s", save ? "saved" : "changes dropped");
}

void press(const Target& target) {
    if (target.part != Part::None) {
        haptics::pulse(pointer::activeHand(), 0.4f, 20);
    }
    if (g_measuring) {
        if (target.part == Part::Cancel) {
            stopMeasuring("cancelled");
        }
        return;
    }
    if (target.part == Part::Measure) {
        g_calibration = {};
        g_measuring = true;
        g_measuringSince = nowMs();
        g_progress = 0;
        g_dirty = true;
        return;
    }
    if (target.part == Part::Save || target.part == Part::Cancel) {
        close(target.part == Part::Save);
        return;
    }
    if (target.part == Part::Tab) {
        g_tab = target.row;
        g_dirty = true;
        return;
    }
    if (target.row < 0) {
        return;
    }
    const Setting& setting = *g_rows[static_cast<size_t>(target.row)].setting;
    const float step = (setting.max - setting.min) / kSteps;
    if (target.part == Part::Toggle) {
        setting.write(*setting.toggle ? 0.0f : 1.0f);
    } else if (target.part == Part::Minus || target.part == Part::Plus) {
        setting.write(setting.read() + (target.part == Part::Plus ? step : -step));
    } else if (target.part == Part::Track) {
        g_held = target;
    }
    g_dirty = true;
}

void drag(int x) {
    const Row& row = g_rows[static_cast<size_t>(g_held.row)];
    const float at = static_cast<float>(x - row.area.left - kTrackX) / kTrackWidth;
    const float before = row.setting->read();
    row.setting->write(row.setting->min + std::clamp(at, 0.0f, 1.0f) * (row.setting->max - row.setting->min));
    g_dirty |= row.setting->read() != before;
    if (row.setting->number == &g_config.vibration && row.setting->read() != before) {
        haptics::pulse(pointer::activeHand(), 0.8f, 40); // to feel what is being set
    }
}

} // namespace

void update(xr::Frame& frame, bool toggleKey) {
    const bool buttons = frame.hands[0].stickClick && frame.hands[1].stickClick;
    if ((buttons && !g_buttonsDown) || toggleKey) {
        if (g_open) {
            close(true);
        } else {
            open();
        }
    }
    g_buttonsDown = buttons;
    if (!g_open) {
        return;
    }

    const float height = g_config.settingsHeight;
    const float width = height * static_cast<float>(kWidth) / static_cast<float>(g_height);
    const bool click = pointer::chooseHand(frame);
    Vec2 at;
    if (g_place) {
        g_place = false;
        const Quat heading = yawOnly(frame.head.rotation);
        g_pose = {frame.head.position + rotate(heading, {0, -0.1f, g_config.settingsDistance}), heading};
    }
    const bool pointing = pointer::aim(frame, frame.pointers, g_pose, width, height, at);
    const int x = static_cast<int>(at.x * kWidth), y = static_cast<int>(at.y * static_cast<float>(g_height));
    const Target hover = pointing ? targetAt(x, y) : Target{};
    if (hover != g_hover) {
        g_hover = hover;
        g_dirty = true;
        if (hover.part != Part::None) {
            haptics::pulse(pointer::activeHand(), 0.12f, 15);
        }
    }
    if (click && !g_wasClick) {
        press(hover);
    } else if (!click) {
        g_held = {};
    }
    g_wasClick = click;
    if (!g_open) {
        frame.pointers = {};
        return;
    }
    if (g_held.part == Part::Track && pointing) {
        drag(x);
    }
    if (g_measuring) {
        measure(frame);
    }
    if (g_dirty) {
        g_dirty = false;
        paint();
    }
    frame.settings = {g_buffers[g_buffer].data(), kWidth, g_height, g_version, g_pose, width};
}

bool isOpen() {
    return g_open;
}

bool dragging() {
    return g_open && g_held.part == Part::Track;
}

void recentre() {
    g_place = true;
}

} // namespace sonsvr::settings_panel
