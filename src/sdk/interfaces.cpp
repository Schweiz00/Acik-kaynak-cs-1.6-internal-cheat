// =========================================================================
//  sdk::interfaces::init() — hw.dll global'lerini offset'ler üzerinden çöz.
//
//  Çağrıldığında hw.dll zaten yüklü olmalı (dllmain bekliyor).
//  Tüm pointer'lar statik adreslere işaret eder; runtime'da değişmez.
// =========================================================================
#include "interfaces.h"
#include "offsets.h"
#include "../core/logger.h"
#include <windows.h>

namespace sdk::interfaces {

Engine engine;

bool init() {
    uintptr_t hw = (uintptr_t)GetModuleHandleA("hw.dll");
    if (!hw) { core::log::err("interfaces::init: hw.dll not found"); return false; }

    using namespace sdk::offsets::hw;

    // ---- entity array -------------------------------------------------------
    // RVA_CL_ENTITIES_PTR = pointer-to-pointer. Dereference once to get array base.
    engine.entities = *reinterpret_cast<cl_entity_s**>(hw + RVA_CL_ENTITIES_PTR);

    // ---- local player number (0-indexed) ------------------------------------
    engine.local_player_index = reinterpret_cast<int*>(hw + RVA_CL_PLAYERNUM);

    // ---- view angles vec3_t [pitch, yaw, roll] ------------------------------
    engine.viewangles = reinterpret_cast<float*>(hw + RVA_CL_VIEWANGLES);

    // ---- max clients --------------------------------------------------------
    // Cache the value; for a singleplayer bot session this never changes.
    engine.maxclients = *reinterpret_cast<int*>(hw + RVA_CL_MAXCLIENTS);
    if (engine.maxclients <= 0 || engine.maxclients > 32)
        engine.maxclients = 32;

    core::log::info("interfaces::init ok");
    core::log::info("  entities    = %p", engine.entities);
    core::log::info("  playernum*  = %p  (val=%d)", engine.local_player_index,
                    engine.local_player_index ? *engine.local_player_index : -1);
    core::log::info("  viewangles* = %p", engine.viewangles);
    core::log::info("  maxclients  = %d", engine.maxclients);

    // entities ana menüde NULL olabilir — harita açılınca dolacak.
    // Hook'lar runtime'da her frame yeniden okuyor, cache'e bağımlı değil.
    return true;
}

void shutdown() {}

} // namespace sdk::interfaces
