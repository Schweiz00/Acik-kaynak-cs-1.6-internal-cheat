// =========================================================================
//  3. SAHIS KAMERASI
//
//  UC SLOT birden gerekiyor ve sebebi onemli:
//
//   slot 15  CL_IsThirdPerson(void) -> int
//       MOTOR bunu sorar: 1 donersek oyuncunun kendi modelini cizer ve
//       viewmodel'i (eldeki silah) gizler.
//
//   slot 16  CL_CameraOffset(float* ofs)
//       Motorun bazi yollari bunu kullanir; tamamlik icin dolduruyoruz.
//
//   slot 19  V_CalcRefdef(ref_params_t* pparams)   <-- ASIL IS BURADA
//       Kameranin gercek konumu burada hesaplanir.
//
//  NEDEN 15+16 YETMEDI (ilk denemede yasanan hata):
//  cldll_func_t, MOTORUN client.dll'i cagirdigi tablodur. client.dll kendi
//  V_CalcRefdef'inin icinde kendi IC CL_CameraOffset'ini cagirir — o cagri
//  tablodan GECMEZ. Dolayisiyla slot 16'yi degistirmek goruntuyu hic
//  etkilemiyor; sadece slot 15 ise yariyor ve "model gorunur oldu ama
//  kamera yerinde kaldi" tablosu ciktiyordu.
//  Cozum: V_CalcRefdef'ten DONDUKTEN sonra pparams->vieworg'u kendimiz
//  geri tasiyoruz; duvara girmemek icin de bir trace atiyoruz.
// =========================================================================
#include "hooks.h"
#include "../core/logger.h"
#include "../sdk/offsets.h"
#include "../sdk/trace.h"
#include "../sdk/localview.h"
#include "../features/cheats.h"
#include "../features/legitbot.h"

#include <windows.h>
#include <cstdint>
#include <cmath>

namespace hooks::thirdperson {

using Fn_IsThird  = int (__cdecl*)(void);
using Fn_CamOfs   = void(__cdecl*)(float*);
using Fn_CalcRef  = void(__cdecl*)(void*);

static Fn_IsThird o_IsThird = nullptr;
static Fn_CamOfs  o_CamOfs  = nullptr;
static Fn_CalcRef o_CalcRef = nullptr;

static void** g_slot_third = nullptr;
static void** g_slot_cam   = nullptr;
static void** g_slot_ref   = nullptr;

int g_dbg_third_calls = 0;
int g_dbg_ref_calls   = 0;

// ref_params_t'nin offsets.h'de olmayan alanlari. Dogrulama: hw.dll 0x1DC1B70
// yapiyi bu ofsetlerle doldurur; client.dll V_CalcNormalRefdef (0x196BFD8)
// @160'i viewangles'a ekler, V_CalcRefdef (0x196D925) @72'yi, izleyici kolu
// (0x196D5FF) @224'u okur.
static constexpr uintptr_t OFF_PAUSED     = 72;
static constexpr uintptr_t OFF_PUNCHANGLE = 160;
static constexpr uintptr_t OFF_NEXTVIEW   = 224;

static uintptr_t hw_base() {
    static uintptr_t s = 0;
    if (!s) s = reinterpret_cast<uintptr_t>(GetModuleHandleA("hw.dll"));
    return s;
}

static float clamp_dist(float d) {
    if (d < 20.f)  return 20.f;
    if (d > 400.f) return 400.f;
    return d;
}

// ---------------------------------------------------------------- slot 15
static int __cdecl hk_IsThird(void) {
    g_dbg_third_calls++;
    if (cheats::g.thirdperson) return 1;
    return o_IsThird ? o_IsThird() : 0;
}

// ---------------------------------------------------------------- slot 16
static void __cdecl hk_CamOfs(float* ofs) {
    if (o_CamOfs) o_CamOfs(ofs);
    if (!cheats::g.thirdperson || !ofs) return;

    const uintptr_t hw = hw_base();
    if (!hw) return;
    const float* va = reinterpret_cast<const float*>(
                          hw + sdk::offsets::hw::RVA_CL_VIEWANGLES);
    ofs[0] = va[0];
    ofs[1] = va[1];
    ofs[2] = clamp_dist(cheats::g.thirdperson_dist);
}

// ---------------------------------------------------------------- slot 19

// Son tasinan kamera ve tasinmadan onceki goz konumu.
static float s_eye[3] = {};
static float s_cam[3] = {};

// Kamerayi bakis yonunun tersine tasir; duvara girmesin diye trace atar.
static void pull_back(uintptr_t hw, float org[3], const float va[3])
{
    // Bakis yonu (GoldSrc AngleVectors forward)
    const float D2R = 3.14159265f / 180.f;
    const float cp = cosf(va[0] * D2R), sp = sinf(va[0] * D2R);
    const float cy = cosf(va[1] * D2R), sy = sinf(va[1] * D2R);
    const float fwd[3] = { cp * cy, cp * sy, -sp };
    const float d = clamp_dist(cheats::g.thirdperson_dist);

    float want[3];
    for (int k = 0; k < 3; ++k) want[k] = org[k] - fwd[k] * d;

    // Carparsa duvarin biraz onunde dur (motorun chase-cam'i de boyle yapar).
    sdk::trace::Result t;
    sdk::trace::line(hw, org, want, t);
    for (int k = 0; k < 3; ++k) {
        s_eye[k] = org[k];
        org[k] = s_cam[k] = t.hit ? t.end[k] + t.norm[k] * 4.f : want[k];
    }
}

static void __cdecl hk_CalcRef(void* pparams)
{
    if (!o_CalcRef) return;
    if (!pparams) { o_CalcRef(pparams); return; }

    auto* base = reinterpret_cast<uint8_t*>(pparams);
    // Izleyicideki kucuk pencere ayni karede ikinci tur olarak gelir.
    const bool inset = *reinterpret_cast<const int*>(base + OFF_NEXTVIEW) != 0;

    // Geri tepme yok: punch yalnizca bu cagri boyunca sifirlanir. Motor donuste
    // ref_params'i cl.punchangle'a geri yazar (hw 0x1DC1EE4); eski deger geri
    // konmazsa LegitBot'un okudugu gercek tepme de silinirdi.
    float* punch = reinterpret_cast<float*>(base + OFF_PUNCHANGLE);
    const float saved[3] = { punch[0], punch[1], punch[2] };
    const bool  no_punch = cheats::g.no_recoil;
    if (no_punch) punch[0] = punch[1] = punch[2] = 0.f;

    o_CalcRef(pparams);

    if (no_punch) { punch[0] = saved[0]; punch[1] = saved[1]; punch[2] = saved[2]; }

    g_dbg_ref_calls++;

    using namespace sdk::offsets::hw;
    float* org = reinterpret_cast<float*>(base + refparams::vieworg);
    float* va  = reinterpret_cast<float*>(base + refparams::viewangles);

    // Oyun duraklatilinca client.dll konumu yeniden hesaplamaz; motor gecen
    // karede bizim tasidigimiz kamerayi geri verir. Goz konumuna donmezsek
    // kamera her karede bir mesafe daha geriye kacar.
    const bool paused = *reinterpret_cast<const int*>(base + OFF_PAUSED) != 0;
    if (paused &&
        org[0] == s_cam[0] && org[1] == s_cam[1] && org[2] == s_cam[2]) {
        org[0] = s_eye[0]; org[1] = s_eye[1]; org[2] = s_eye[2];
    }

    // LegitBot gorunur kilit: ates sirasinda ve kilit bitince ekran kaymaz.
    // Duraklatmada aci da gecen kareden kalir, ikinci kez duzeltilmez.
    if (cheats::g.legitbot && !paused) features::legitbot::adjust_camera(va);

    if (cheats::g.thirdperson) {
        const uintptr_t hw = hw_base();
        if (hw) pull_back(hw, org, va);
    }

    // ESP bu kamerayla cizer; kucuk pencerenin kamerasi ana ekrani bozmasin.
    if (inset) return;
    auto& cam = sdk::localview::g_camera;
    for (int k = 0; k < 3; ++k) {
        cam.origin[k] = org[k];
        cam.angles[k] = va[k];
    }
    cam.time  = GetTickCount();
    cam.valid = true;
}

// ---------------------------------------------------------------- kurulum
template <class Fn>
static bool hook_slot(uintptr_t addr, Fn hook, Fn& orig, void**& out_slot,
                      const char* name)
{
    void** slot = reinterpret_cast<void**>(addr);
    void*  fn   = reinterpret_cast<void*>(hook);

    if (*slot == fn) {
        core::log::info("thirdperson: %s zaten hook'lu", name);
        out_slot = slot;
        return true;
    }
    // Orijinal, slot'a yazmadan ONCE atanir: oyun thread'i yazdigimiz anda
    // kancaya girebilir ve orijinali cagirabilmelidir.
    orig = reinterpret_cast<Fn>(*slot);

    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) {
        core::log::err("thirdperson: %s VirtualProtect basarisiz", name);
        return false;
    }
    *slot = fn;
    VirtualProtect(slot, sizeof(void*), old, &old);

    out_slot = slot;
    core::log::info("thirdperson: %s hooked (slot=%p orig=%p)", name, slot,
                    reinterpret_cast<void*>(orig));
    return true;
}

bool install() {
    const uintptr_t hw = hw_base();
    if (!hw) { core::log::err("thirdperson: hw.dll yok"); return false; }

    using namespace sdk::offsets::hw;

    bool a = hook_slot(hw + RVA_CB_CL_ISTHIRDPERSON, &hk_IsThird, o_IsThird,
                       g_slot_third, "CL_IsThirdPerson");
    bool b = hook_slot(hw + RVA_CB_CL_CAMERAOFFSET, &hk_CamOfs, o_CamOfs,
                       g_slot_cam, "CL_CameraOffset");
    // V_CalcRefdef KRITIK: orijinali cagirmadan hook takarsak tum view
    // kurulumu atlanir ve ekran tamamen bozulur. Slot bossa HIC dokunma.
    bool c = false;
    if (*reinterpret_cast<void**>(hw + RVA_CB_V_CALCREFDEF) == nullptr)
        core::log::err("thirdperson: V_CalcRefdef slot bos — hook takilmadi");
    else
        c = hook_slot(hw + RVA_CB_V_CALCREFDEF, &hk_CalcRef, o_CalcRef,
                      g_slot_ref, "V_CalcRefdef");

    return a && b && c;
}

void remove() {
    DWORD old;
    auto unhook = [&](void**& slot, void* orig) {
        if (!slot || !orig) return;
        VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
        *slot = orig;
        VirtualProtect(slot, sizeof(void*), old, &old);
        slot = nullptr;
    };
    unhook(g_slot_ref,   reinterpret_cast<void*>(o_CalcRef));
    unhook(g_slot_cam,   reinterpret_cast<void*>(o_CamOfs));
    unhook(g_slot_third, reinterpret_cast<void*>(o_IsThird));
}

} // namespace hooks::thirdperson
