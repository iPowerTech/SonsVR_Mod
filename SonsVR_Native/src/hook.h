#pragma once

namespace sonsvr {

// Puts a function of the mod in front of one of the game. Logs what happened.
bool hook(const char* name, void* target, void* replacement, void** original);

template <class R, class... Args>
bool hook(const char* name, void* target, R (*replacement)(Args...), R (**original)(Args...)) {
    return hook(name, target, reinterpret_cast<void*>(replacement), reinterpret_cast<void**>(original));
}

} // namespace sonsvr
