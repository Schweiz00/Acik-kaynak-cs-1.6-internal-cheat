#pragma once
// =========================================================================
//  Işın izleme (PM_TraceLine) — projedeki tek kopya.
//
//  pmtrace_t : fraction @16, endpos @20, plane.normal @32, ent @48 (physent)
//  physent_t : player @0x20, info @0x50 (entity numarası), boy 0xE0
//
//  Oyuncular da physent listesindedir: göz → hedef ışını hedefin kendi
//  gövdesinde durur. Eski "40 birim yakınsa görünür" payı bunu gizliyordu ama
//  duvarın hemen arkasındaki oyuncuyu da görünür sayıyordu. Burada çarpılan
//  physent hedefin kendisiyse atlanıp ışın sürdürülür.
// =========================================================================
#include <windows.h>
#include <cstdint>
#include "offsets.h"

namespace sdk::trace {

struct Result {
    bool  ok      = false;              // motor geçerli sonuç döndürdü
    bool  hit     = false;
    float end[3]  = {};
    float norm[3] = { 0.f, 0.f, 1.f };
    int   physent = -1;
};

inline void line(uintptr_t hw, const float from[3], const float to[3],
                 Result& r, int ignore = -1)
{
    using Fn = void*(__cdecl*)(float*, float*, int, int, int);
    auto fn = reinterpret_cast<Fn>(hw + offsets::hw::RVA_FN_PM_TraceLine);

    float a[3] = { from[0], from[1], from[2] };
    float b[3] = { to[0],   to[1],   to[2]   };
    r = Result{};
    r.end[0] = b[0]; r.end[1] = b[1]; r.end[2] = b[2];

    __try {
        const auto* p = static_cast<const uint8_t*>(fn(a, b, 0, 2, ignore));
        if (!p) return;
        const float frac = *reinterpret_cast<const float*>(p + 16);
        if (!(frac >= 0.f && frac <= 1.f)) return;
        for (int k = 0; k < 3; ++k) {
            r.end[k]  = reinterpret_cast<const float*>(p + 20)[k];
            r.norm[k] = reinterpret_cast<const float*>(p + 32)[k];
        }
        r.physent = *reinterpret_cast<const int*>(p + 48);
        r.hit     = frac < 1.f;
        r.ok      = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        r.ok = false;
    }
}

// physent -> entity numarası ve oyuncu mu bilgisi. Geçersizse false.
inline bool physent_info(uintptr_t hw, int pe, int& entity, bool& is_player)
{
    __try {
        const uintptr_t pm = *reinterpret_cast<const uintptr_t*>(
                                 hw + offsets::hw::RVA_PMOVE_PTR);
        if (!pm || pe <= 0 || pe >= *reinterpret_cast<const int*>(pm + 0x24C))
            return false;                               // 0 = dünya
        const uintptr_t e = pm + 0x250 + static_cast<size_t>(pe) * 0xE0;
        is_player = *reinterpret_cast<const int*>(e + 0x20) != 0;
        entity    = *reinterpret_cast<const int*>(e + 0x50);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// from -> to arası açık mı? target'ın kendi gövdesi engel sayılmaz.
// through_players: aradaki öteki oyuncular da engel sayılmaz (ESP için).
// Işın izlenemezse "görünmez" döner: emin olunmayan nokta hedef alınmaz.
inline bool visible(uintptr_t hw, const float from[3], const float to[3],
                    int target, bool through_players = false)
{
    constexpr float TOL = 4.f;
    float s[3] = { from[0], from[1], from[2] };
    int ignore = -1;

    for (int step = 0; step < 4; ++step) {
        Result r;
        line(hw, s, to, r, ignore);
        if (!r.ok) return false;

        const float dx = r.end[0] - to[0];
        const float dy = r.end[1] - to[1];
        const float dz = r.end[2] - to[2];
        if (!r.hit || dx*dx + dy*dy + dz*dz <= TOL * TOL) return true;

        int  entity    = 0;
        bool is_player = false;
        if (r.physent == ignore ||
            !physent_info(hw, r.physent, entity, is_player)) return false;
        if (entity != target && !(through_players && is_player)) return false;

        ignore = r.physent;
        s[0] = r.end[0]; s[1] = r.end[1]; s[2] = r.end[2];
    }
    return false;
}

} // namespace sdk::trace
