#pragma once
// =========================================================================
//  Yerel oyuncunun görüşü: göz yüksekliği, yer teması, görüş açısı, kamera.
//
//  playermove_t offsetleri HLSDK dizilişidir; numphysent'in 0x24C'ye düşmesi
//  (oyundaki hw.dll ile aynı) dizilişi doğrular.
// =========================================================================
#include <windows.h>
#include <cstdint>
#include "offsets.h"

namespace sdk::localview {

struct PMove {
    bool  ok         = false;
    float view_z     = 0.f;    // view_ofs.z
    int   movetype   = 0;
    bool  on_ground  = false;
    int   waterlevel = 0;
    float vel_z      = 0.f;
};

inline PMove pmove(uintptr_t hw)
{
    PMove m;
    __try {
        const uintptr_t p = *reinterpret_cast<const uintptr_t*>(
                                hw + offsets::hw::RVA_PMOVE_PTR);
        if (!p) return m;
        m.view_z     = *reinterpret_cast<const float*>(p + 0x88);
        m.movetype   = *reinterpret_cast<const int*>(p + 0xDC);
        m.on_ground  = *reinterpret_cast<const int*>(p + 0xE0) != -1;
        m.waterlevel = *reinterpret_cast<const int*>(p + 0xE4);
        m.vel_z      = *reinterpret_cast<const float*>(p + 0x64);
        m.ok         = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        m.ok = false;
    }
    return m;
}

// Son tahmin edilen komuttan sonraki hareket durumu.
struct Motion {
    bool  ok        = false;
    float vel[3]    = {};
    float punch_yaw = 0.f;
    float maxspeed  = 0.f;     // silaha göre
    float friction  = 1.f;
    float gravity   = 0.f;     // sv_gravity * oyuncu çarpanı
    float airaccel  = 0.f;     // sv_airaccelerate
    bool  ducked    = false;
};

inline Motion motion(uintptr_t hw)
{
    Motion m;
    __try {
        const uintptr_t p = *reinterpret_cast<const uintptr_t*>(
                                hw + offsets::hw::RVA_PMOVE_PTR);
        const uintptr_t vars = p ? *reinterpret_cast<const uintptr_t*>(p + 0x4F4F0) : 0;
        if (!vars) return m;
        for (int k = 0; k < 3; ++k)
            m.vel[k] = *reinterpret_cast<const float*>(p + 0x5C + 4 * k);
        m.punch_yaw = *reinterpret_cast<const float*>(p + 0xA4);
        m.ducked    = (*reinterpret_cast<const int*>(p + 0xB8) & (1 << 14)) != 0;
        m.friction  = *reinterpret_cast<const float*>(p + 0xC4);
        m.maxspeed  = *reinterpret_cast<const float*>(p + 0x1F4);
        m.airaccel  = *reinterpret_cast<const float*>(vars + 0x14);
        const float own = *reinterpret_cast<const float*>(p + 0xC0);
        m.gravity   = *reinterpret_cast<const float*>(vars)
                    * (own != 0.f ? own : 1.f);         // PM de 0'ı 1 sayar
        m.ok        = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        m.ok = false;
    }
    return m;
}

// Göz yüksekliği. Çömelme ~0,4 sn sürer; tuşa bakıp 17 -> 12 atlamak nişanı
// zıplatıyordu. pmove değeri geçişi de içerir, okunamazsa eski kural kalır.
inline float eye_height(uintptr_t hw, bool ducked)
{
    const PMove m = pmove(hw);
    if (m.ok && m.view_z >= 5.f && m.view_z <= 30.f) return m.view_z;
    return ducked ? 12.f : 17.f;
}

// Yatay görüş açısı (derece): client.dll gHUD.m_iFOV. HUD_UpdateClientData
// motora bu değeri verir; dürbünde küçülür (AWP 40 / 10).
inline float fov()
{
    static uintptr_t s_cl = 0;
    if (!s_cl) s_cl = reinterpret_cast<uintptr_t>(GetModuleHandleA("client.dll"));
    if (!s_cl) return 90.f;
    __try {
        const int f = *reinterpret_cast<const int*>(
                          s_cl + offsets::client::RVA_HUD_FOV);
        return (f >= 1 && f < 170) ? static_cast<float>(f) : 90.f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 90.f;
    }
}

// Son karede gerçekten çizilen kamera (V_CalcRefdef kancası doldurur). ESP
// bunu kullanır: izleyici modu, 3. şahıs ve geri tepmede kutular kaymaz.
struct Camera {
    float origin[3] = {};
    float angles[3] = {};
    DWORD time      = 0;
    bool  valid     = false;
};
inline Camera g_camera;

inline bool camera(float origin[3], float angles[3])
{
    if (!g_camera.valid || GetTickCount() - g_camera.time > 250u) return false;
    for (int k = 0; k < 3; ++k) {
        origin[k] = g_camera.origin[k];
        angles[k] = g_camera.angles[k];
    }
    return true;
}

} // namespace sdk::localview
