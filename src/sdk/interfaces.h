#pragma once
#include <cstdint>

// =========================================================================
//  Resolved engine pointers. Filled by sdk::interfaces::init() after the
//  patterns in offsets.h match in the loaded hw.dll / client.dll.
// =========================================================================

struct cl_entity_s;              // from HLSDK engine/cl_entity.h
struct cl_enginefuncs_s;         // from HLSDK engine/eiface.h or cdll_int.h

namespace sdk::interfaces {

    struct Engine {
        // Pointer to the client-side entity array, 1-based index.
        cl_entity_s* entities = nullptr;

        // Local player slot index (1..maxclients).
        int*         local_player_index = nullptr;

        // View angles the mouse/engine writes to. [pitch, yaw, roll]
        float*       viewangles = nullptr;

        // Engine function table (trace, PM, etc).
        cl_enginefuncs_s* funcs = nullptr;

        // Max players in this match (cached from gEngfuncs).
        int maxclients = 32;
    };

    extern Engine engine;

    bool init();
    void shutdown();
}
