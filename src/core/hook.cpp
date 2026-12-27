#include "hook.h"

namespace core::hook {

bool init() {
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK) {
        log::err("MH_Initialize failed: %d", (int)s);
        return false;
    }
    log::info("MinHook up");
    return true;
}

void shutdown() {
    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
}

}
