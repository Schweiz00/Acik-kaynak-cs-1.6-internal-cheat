#pragma once
// =========================================================================
//  Kemik verisi yokken kullanilan hitbox noktasi (fallback).
//
//  NEDEN: Eski fallback origin + HBOX_Z * (comelmede 0.5) idi.
//  FK (terror.mdl) + canli bone verisi:
//    - Ayakta idle1       : kafa merkezi origin + ~(9.9, -2.4, 19.5)
//    - Comelik crouch_idle: kafa merkezi origin + ~(3.6, -4.4, 20.5)
//    - Canli comelik bone : dz = 19.1 .. 20.5
//  PM_Duck tam comelmede origin.z'yi 18 asagi cektigi icin kafa origin'e
//  gore AYNI yukseklikte (~+20) kalir. Eski 28*0.5 = +14 fallback'i boyun/
//  ust gogse denk geliyordu -> comelen dusmanda govdeye nisan.
//
//  Ayrica kafa model uzayinda govde merkezine gore one/yan egiktir; bu
//  yuzden nokta entity'nin kendi acilari (engine R_StudioSetupBones ile ayni
//  AngleMatrix: pitch isareti ters) ile donusturulur. Boylece kemik verisi
//  olmayan ilk tick'te de kafa hizasi tutturulur.
// =========================================================================
#include <cstdint>
#include <cmath>
#include "offsets.h"

namespace sdk {
namespace hb_fallback {

inline bool finite3f(const float* v) {
    return v[0] == v[0] && v[1] == v[1] && v[2] == v[2] &&
           v[0] > -1.0e6f && v[0] < 1.0e6f &&
           v[1] > -1.0e6f && v[1] < 1.0e6f &&
           v[2] > -1.0e6f && v[2] < 1.0e6f;
}

// hb: 0=Head 1=Chest 2=Stomach 3=Legs. out = dunya uzayi nokta.
inline void point(const uint8_t* ent, const float* o, int hb, bool crouched,
                  float out[3])
{
    if (!o) { out[0] = out[1] = out[2] = 0.f; return; }
    if (hb < 0 || hb > 3) hb = 0;

    // Model uzayi hitbox merkezleri (origin'e gore).
    // Bonecache secimiyle eslesir: head=hb11, chest=hb8 (Spine2),
    // stomach=hb0 (Pelvis), legs=ayak.
    static const float STAND[4][3] = {
        {  9.9f, -2.4f,  21.7f },   // Head (merkezin üstü, bkz. bonecache HEAD_UP)
        {  3.0f, -2.0f,   9.8f },   // Chest
        { -2.9f, -0.4f,  -2.8f },   // Stomach
        {  0.0f,  0.0f, -33.0f },   // Legs (foot)
    };
    static const float CROUCH[4][3] = {
        {  3.6f, -4.4f,  22.7f },   // Head (crouch_idle)
        { -3.6f, -0.2f,  12.5f },   // Chest
        {-13.8f,  4.4f,   4.6f },   // Stomach
        { -7.0f,  0.3f, -16.0f },   // Legs (foot)
    };
    const float* m = crouched ? CROUCH[hb] : STAND[hb];

    const float* a = ent
        ? reinterpret_cast<const float*>(ent + offsets::hw::entity::angles)
        : nullptr;
    if (a && finite3f(a)) {
        // Engine AngleMatrix (hw sub_1D62980) entity angles[0]'i ters cevirir.
        const float p  = -a[0] * 0.017453292f;
        const float y  =  a[1] * 0.017453292f;
        const float r  =  a[2] * 0.017453292f;
        const float cp = cosf(p), sp = sinf(p);
        const float cy = cosf(y), sy = sinf(y);
        const float cr = cosf(r), sr = sinf(r);

        const float m0 = cp * cy;
        const float m1 = sr * sp * cy - cr * sy;
        const float m2 = cr * sp * cy + sr * sy;
        const float m3 = cp * sy;
        const float m4 = sr * sp * sy + cr * cy;
        const float m5 = cr * sp * sy - sr * cy;
        const float m6 = -sp;
        const float m7 = sr * cp;
        const float m8 = cr * cp;

        out[0] = o[0] + m0 * m[0] + m1 * m[1] + m2 * m[2];
        out[1] = o[1] + m3 * m[0] + m4 * m[1] + m5 * m[2];
        out[2] = o[2] + m6 * m[0] + m7 * m[1] + m8 * m[2];
    } else {
        out[0] = o[0] + m[0];
        out[1] = o[1] + m[1];
        out[2] = o[2] + m[2];
    }
}

} // namespace hb_fallback
} // namespace sdk
