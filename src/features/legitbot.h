#pragma once
#include <cstdint>

// =========================================================================
//  LegitBot. Ayarlar cheats::Settings icinde lgt_* alanlaridir.
//
//  cl_createmove hook'u her tick features::legitbot::tick() cagirir;
//  LegitBot kapaliyken reset() durumu temizler.
// =========================================================================

namespace features::legitbot {

// usercmd_t alanlarina isaretciler (cl_createmove.cpp'deki offsetlerle ayni).
struct Cmd {
    float*    viewangles  = nullptr;   // pitch, yaw, roll
    float*    forwardmove = nullptr;
    float*    sidemove    = nullptr;
    uint16_t* buttons     = nullptr;
};

// punch_pitch / punch_yaw: CL_CreateMove orijinalinden ONCE alinan
// punchangle snapshot'i (derece). Recoil kontrolu ve tapping bunu kullanir.
void tick(uintptr_t hw, Cmd& cmd, float punch_pitch, float punch_yaw);

// Durumu birak (LegitBot kapaninca / harita gecisinde).
void reset();

// Gorunur modda cizilecek kamera acisini (pitch, yaw) duzeltir. Kilitliyken
// aci hedefe sabitlenir: ates sirasinda punchangle / g_ev_punchangle degisse
// bile ekran kaymaz. Kilit bitince telafinin kalan payi eklenir, ekran asagi
// dusmez. Aci o karede yeniden hesaplanmis olmali (duraklatmada cagirma).
void adjust_camera(float angles[2]);

// Menu teşhisi
extern int   g_dbg_target;      // son secilen hedef entity (-1 = yok)
extern int   g_dbg_hitbox;      // 0=Head 1=Chest 2=Stomach 3=Legs
extern float g_dbg_aim_pitch;
extern float g_dbg_aim_yaw;
extern bool  g_dbg_psilent;
extern bool  g_dbg_ac_blocked;  // AC bypass adim limiti uygulandi mi
extern int   g_dbg_shots;       // autoshoot ile atilan atis sayisi

// Bu tick'teki filtre sayaçlari - "neden hedef yok" teshisi
extern int   g_dbg_ent_scan;    // incelenen entity
extern int   g_dbg_ent_model;   // modelindex gecerli
extern int   g_dbg_ent_alive;   // olu degil + can gecerli
extern int   g_dbg_ent_team;    // takim filtresini gecti
extern int   g_dbg_ent_fov;     // FOV konisinde bir nokta var
extern int   g_dbg_ent_vis;     // gorunurlukten gecti
extern float g_dbg_dt;          // son QPC dt (ms)
extern float g_dbg_factor;      // son yay dogal frekansi omega (1/s, kucuk = yavas)

} // namespace features::legitbot
