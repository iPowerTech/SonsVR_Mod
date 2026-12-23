#include "hook.h"

#include "log.h"

#include <MinHook.h>

namespace sonsvr {

bool hook(const char* name, void* target, void* replacement, void** original) {
    MH_STATUS status = MH_CreateHook(target, replacement, original);
    if (status == MH_OK) {
        status = MH_EnableHook(target);
    }
    if (status != MH_OK) {
        LOG_ERROR("Could not hook %s: %s", name, MH_StatusToString(status));
        return false;
    }
    LOG_INFO("Hooked %s", name);
    return true;
}

} // namespace sonsvr
