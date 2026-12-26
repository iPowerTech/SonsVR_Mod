#include "labels.h"

#include "clock.h"
#include "gameplay.h"
#include "hands.h"
#include "hook.h"
#include "log.h"
#include "pointer.h"
#include "reach.h"
#include "unity.h"

#include <set>
#include <string>

namespace sonsvr::labels {

namespace {

using il2cpp::MethodInfo;
using il2cpp::Object;
using il2cpp::String;
using unity::api;

// LS, RS: sticks. L3, R3: pressing them. LG, RG: grips. LT, RT: triggers. "+SH": hand on the shoulder.
// For a right-handed player; mirrored() has the others.
struct Label {
    const char* control; // without the device
    const char* text;
};
// What gameplay.cpp presses on the gamepad, and in menus on keyboard and mouse. The keyboard is complete
// because the game shows it as soon as a beam has moved the mouse.
constexpr Label kLabels[] = {
    {"buttonSouth", "RG"},      {"buttonEast", "X"},       {"buttonWest", "B"},      {"buttonNorth", "A"},
    {"leftShoulder", "LG+RS"},  {"rightShoulder", "LG+RS"}, {"leftTrigger", "LT"},   {"rightTrigger", "RT"},
    {"leftStickPress", "RS"},   {"rightStickPress", "RS"}, {"leftStick", "LS"},      {"leftStick/up", "LS"},
    {"leftStick/down", "LS"},   {"leftStick/left", "LS"},  {"leftStick/right", "LS"}, {"dpad/up", "RG+SH"},
    {"dpad/down", "Y"},         {"dpad/left", "R3"},       {"dpad/right", "L3"},     {"start", "L3"},
    {"select", "LG+B"},
    {"e", "RG"},                {"z", "RG"},               {"g", "X"},               {"escape", "X"},
    {"x", "B"},                 {"c", "B"},                {"r", "B"},               {"space", "A"},
    {"q", "LG+RS"},             {"leftShift", "RS"},       {"leftCtrl", "RS"},       {"w", "LS"},
    {"a", "LS"},                {"s", "LS"},               {"d", "LS"},              {"i", "Y"},
    {"l", "R3"},                {"b", "RG+SH"},            {"t", "RG+SH"},           {"m", "LG+SH"},
    {"#(M)", "LG+SH"},
    {"leftButton", "RT"},       {"rightButton", "LT"},     {"middleButton", "LG+B"},
};

// The same button on the other controller.
std::string mirrored(std::string text) {
    for (size_t i = 0; i < text.size(); ++i) {
        const bool starts = i == 0 || text[i - 1] == '+';
        const bool alone = i + 1 == text.size() || text[i + 1] == '+';
        char& c = text[i];
        if (starts && !alone && (c == 'L' || c == 'R')) {
            c = c == 'L' ? 'R' : 'L';
        } else if (starts && alone) {
            c = c == 'A' ? 'X' : c == 'X' ? 'A' : c == 'B' ? 'Y' : c == 'Y' ? 'B' : c;
        }
    }
    return text;
}

using GetIconFunction = Object*(Object*, String*, bool*, const MethodInfo*);
using GetFunction = Object*(Object*, int, String*, String**, bool*, const MethodInfo*);
GetIconFunction* g_originalGetIcon = nullptr;
GetFunction* g_originalGet = nullptr;
bool g_enabled = true;
std::string g_control; // the one looked up last

const char* labelOf(const std::string& control, const std::string& action) {
    // One key, two meanings.
    if (control == "r" && action.find("Rotate") != std::string::npos) {
        return "LG+RS";
    }
    if (control == "select" && action.find("ToggleInventoryMode") != std::string::npos) {
        return "B";
    }
    if (action.find("SecondaryAction") != std::string::npos && hands::weapon()) {
        return "RG"; // aims
    }
    if (control == "s" && action.find("Skip") != std::string::npos) {
        return "A";
    }
    for (const Label& label : kLabels) {
        if (control == label.control) {
            return label.text;
        }
    }
    return nullptr;
}

// In the backpack the hand with the beam does it, whichever is the main one.
const char* beamLabel(const std::string& control) {
    const bool right = pointer::activeHand() == 1;
    if (control == "leftTrigger" || control == "leftButton") return right ? "RT" : "LT";
    if (control == "rightTrigger" || control == "rightButton") return right ? "RG" : "LG";
    if (control == "buttonSouth" || control == "e") return right ? "RG" : "LG";
    if (control == "buttonEast" || control == "g") return right ? "A" : "X";
    return nullptr;
}

// The hand that takes what the game offers: the main one, or the other one when that touches it.
int takingHand() {
    const int main = gameplay::mainHand();
    return gameplay::playing() && reach::touching(1 - main) ? 1 - main : main;
}

// Some controls have a picture of their own. The standard one is an empty key with text.
Object* hookedGetIcon(Object* self, String* path, bool* isDefault, const MethodInfo* method) {
    Object* icon = g_originalGetIcon(self, path, isDefault, method);
    const std::string full = path != nullptr ? il2cpp::toUtf8(path) : std::string();
    const size_t slash = full.find('/');
    g_control = slash == std::string::npos ? full : full.substr(slash + 1);
    if (g_enabled && icon != nullptr && labelOf(g_control, "") != nullptr) {
        *isDefault = true;
        return unity::field<Object*>(self, api.iconDatabase_default);
    }
    return icon;
}

Object* hookedGet(Object* self, int device, String* action, String** name, bool* isDefault, const MethodInfo* method) {
    g_control.clear();
    Object* icon = g_originalGet(self, device, action, name, isDefault, method);
    if (g_enabled && icon != nullptr && action != nullptr) {
        const std::string id = il2cpp::toUtf8(action);
        const char* label = labelOf(g_control, id);
        std::string shown = label == nullptr ? "" : gameplay::mainHand() == 1 ? label : mirrored(label);
        if (label != nullptr && gameplay::bagInHand() && id.find("InteractWithItem") != std::string::npos) {
            shown = id.find("Alternate") == std::string::npos ? "LG" : "LT"; // the free hand, whichever is the main one
        }
        if ((g_control == "buttonSouth" || g_control == "e") && takingHand() != gameplay::mainHand()) {
            shown = takingHand() == 1 ? "RG" : "LG";
        }
        if (const char* beam = gameplay::inBackpack() ? beamLabel(g_control) : nullptr) {
            shown = beam;
        }
        static std::set<std::string> reported;
        if (reported.insert(id + g_control + shown).second) {
            LOG_INFO("Label of %s (%s): %s", id.c_str(), g_control.c_str(), label != nullptr ? shown.c_str() : "left alone");
        }
        if (label != nullptr) {
            *name = il2cpp::newString(shown.c_str()); // a local variable of the only caller
        }
    }
    return icon;
}

} // namespace

bool install() {
    return hook("IconAssetDatabase.GetIcon", api.IconAssetDatabase_GetIcon.address(), &hookedGetIcon,
                &g_originalGetIcon) &&
           hook("InputBindingData.Get", api.InputBindingData_Get.address(), &hookedGet, &g_originalGet);
}

void update() {
    static int shownFor = -1; // hand
    const int now = gameplay::inBackpack() ? pointer::activeHand() : takingHand();
    if (now == shownFor) {
        return;
    }
    const bool first = shownFor < 0;
    shownFor = now;
    if (first || !g_enabled) {
        return;
    }
    // The game writes a label once and keeps it.
    Object* screen = api.GameObject_Find(unity::text("PlayerStandin/PlayerUI"));
    auto* icons = unity::isAlive(screen)
                      ? api.GameObject_GetComponentsInChildren(screen, api.DynamicInputIcon, true)
                      : nullptr;
    const double start = nowMs();
    int count = 0;
    for (int i = 0; icons != nullptr && i < il2cpp::arrayLength(icons); ++i) {
        Object* icon = il2cpp::arrayItem(icons, i);
        if (unity::isAlive(icon) && unity::field<bool>(icon, api.inputIcon_initialized)) {
            api.DynamicInputIcon_Refresh(icon);
            ++count;
        }
    }
    LOG_INFO("%d labels rewritten for the %s hand in %.1f ms", count, now == 1 ? "right" : "left", nowMs() - start);
}

void disable() {
    g_enabled = false;
}

} // namespace sonsvr::labels
