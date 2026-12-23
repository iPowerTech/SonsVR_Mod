#include "haptics.h"

#include "clock.h"
#include "config.h"
#include "hook.h"
#include "log.h"
#include "unity.h"
#include "xr_runtime.h"

#include <algorithm>
#include <set>
#include <string>

namespace sonsvr::haptics {

namespace {

using il2cpp::MethodInfo;
using unity::api;

constexpr float kShortest = 15; // milliseconds, less is not felt on every controller
constexpr float kRemnant = 5;   // what is left of a pulse after a stronger one, not worth sending

Mixer g_hands[2];

// The game lets a gamepad rumble when the player is hurt, by the name of a pattern. Shots do as well, those are made
// by the mod because only it knows which hands hold the gun.
bool (*g_originalPattern)(il2cpp::String*, bool, const MethodInfo*) = nullptr;
bool hookedPattern(il2cpp::String* pattern, bool anyDevice, const MethodInfo* method) {
    const std::string name = pattern != nullptr ? il2cpp::toUtf8(pattern) : "";
    static std::set<std::string> known;
    if (known.size() < 50 && known.insert(name).second) {
        LOG_INFO("The game asks for the rumble '%s'", name.c_str());
    }
    constexpr struct {
        const char* name;
        float strength, ms;
    } kHurt[] = {{"PlayerDeath", 1.0f, 600}, {"PlayerHitLarge", 1.0f, 280}, {"PlayerHitMed", 0.8f, 200}, {"Player", 0.5f, 150}};
    for (const auto& hurt : kHurt) {
        if (name.starts_with(hurt.name)) {
            both(hurt.strength, hurt.ms);
            break;
        }
    }
    return g_originalPattern(pattern, anyDevice, method);
}

// Explosions and whatever else shakes the view.
bool (*g_originalRumble)(float, float, float, const MethodInfo*) = nullptr;
bool hookedRumble(float low, float high, float seconds, const MethodInfo* method) {
    both(std::max(low, high), seconds * 1000);
    return g_originalRumble(low, high, seconds, method);
}

} // namespace

void Mixer::add(float strength, float ms) {
    if (strength <= 0 || ms <= 0) {
        return;
    }
    const Pulse pulse{std::min(strength, 1.0f), std::max(ms, kShortest)};
    if (count_ < kMost) {
        pulses_[count_++] = pulse;
        return;
    }
    Pulse* weakest = std::min_element(pulses_, pulses_ + count_,
                                      [](const Pulse& a, const Pulse& b) { return a.strength < b.strength; });
    if (weakest->strength < pulse.strength) {
        *weakest = pulse;
    }
}

Mixer::Command Mixer::next(double now) {
    const Pulse* strongest = nullptr;
    size_t kept = 0;
    for (size_t i = 0; i < count_; ++i) {
        Pulse pulse = pulses_[i];
        if (pulse.ends == 0) {
            pulse.ends = now + pulse.ms;
        }
        if (pulse.ends - now > kRemnant) {
            pulses_[kept++] = pulse;
        }
    }
    count_ = kept;
    for (size_t i = 0; i < count_; ++i) {
        const Pulse& pulse = pulses_[i];
        if (strongest == nullptr || pulse.strength > strongest->strength ||
            (pulse.strength == strongest->strength && pulse.ends > strongest->ends)) {
            strongest = &pulse;
        }
    }
    if (strongest == nullptr || (strongest->strength == playing_ && strongest->ends == playingEnds_)) {
        return {};
    }
    playing_ = strongest->strength;
    playingEnds_ = strongest->ends;
    return {true, playing_, static_cast<float>(playingEnds_ - now)};
}

bool install() {
    return hook("InputSystem.Rumble", api.InputSystem_RumblePattern.address(), &hookedPattern, &g_originalPattern) &&
           hook("InputSystem.Rumble, motors", api.InputSystem_Rumble.address(), &hookedRumble, &g_originalRumble);
}

void pulse(int hand, float strength, float ms) {
    g_hands[hand].add(strength, ms);
}

void both(float strength, float ms) {
    pulse(0, strength, ms);
    pulse(1, strength, ms);
}

void update() {
    const double now = nowMs();
    for (int hand = 0; hand < 2; ++hand) {
        const Mixer::Command command = g_hands[hand].next(now);
        if (command.send && g_config.vibration > 0) {
            xr::vibrate(hand, command.strength * g_config.vibration, command.ms);
        }
    }
}

} // namespace sonsvr::haptics
