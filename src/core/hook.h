#pragma once
#include <MinHook.h>
#include "logger.h"

namespace core::hook {

    bool init();
    void shutdown();

    // Install a detour. `original` will be set to the trampoline.
    template <typename Fn>
    bool install(void* target, Fn detour, Fn& original) {
        void* orig = nullptr;
        if (MH_CreateHook(target, reinterpret_cast<void*>(detour), &orig) != MH_OK) {
            log::err("MH_CreateHook @ %p failed", target);
            return false;
        }
        original = reinterpret_cast<Fn>(orig);   // detour hemen çağrılabilir
        if (MH_EnableHook(target) != MH_OK) {
            log::err("MH_EnableHook @ %p failed", target);
            return false;
        }
        return true;
    }
}
