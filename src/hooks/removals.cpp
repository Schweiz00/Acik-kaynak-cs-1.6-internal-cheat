// =========================================================================
//  REMOVALS  —  duman bulutunu ve flash'ın beyaz ekranını çizdirmeme.
//
//  Üç ayrı nokta var; hepsi yalnızca ÇİZİMİ atlar, oyunun kendi durumuna
//  dokunmaz. Bu yüzden ayar kapanınca görüntü bir sonraki karede döner.
//
//   1) HUD_AddEntity (cldll slot 20)
//      Bomba modelleri ve duman bombasının tıklarla saldığı "black_smoke"
//      geçici varlıkları buradan geçer. 0 dönersek o kare çizilmez.
//
//   2) CPartSmokeGrenade::Draw (client.dll sanal tablosu, yuva 2)
//      Bulutun gövdesi. Patlama olayı bu sınıftan onlarca parçacık üretir;
//      bunları HUD_AddEntity değil particleman.dll çizer. Yuva yalnızca bu
//      sınıfın tablosundadır: yağmur, kar ve rüzgâr parçacıkları etkilenmez.
//
//   3) V_FadeAlpha (hw.dll)
//      Ekran karartmasının o karedeki saydamlığını döndürür; 0 ise motor
//      hiçbir şey çizmez.
// =========================================================================
#include "hooks.h"
#include "../core/logger.h"
#include "../core/memory.h"
#include "../sdk/offsets.h"
#include "../features/cheats.h"

#include <windows.h>
#include <cstdint>
#include <cstring>

namespace hooks::removals {

// ---- client.dll ---------------------------------------------------------
// Tablonun RTTI adı ".?AVCPartSmokeGrenade@@". particleman.dll her karede
// yuva 0'ı (Think), sıralamadan sonra yuva 2'yi (call [eax+8], Draw) çağırır.
// Draw: 8B C1 | 8B 0D <g_pParticleMan> | 50 | 8B 11 | FF 52 2C | C3
//       -> thiscall, yığın parametresi yok, dönüş değeri kullanılmıyor.
constexpr uintptr_t RVA_VT_PART_SMOKE   = 0xCF144;
constexpr uintptr_t RVA_FN_PART_THINK   = 0x6A3B0;
constexpr uintptr_t RVA_FN_PART_DRAW    = 0x6AED0;
constexpr uintptr_t RVA_PTR_PARTICLEMAN = 0x125F08;

// ---- hw.dll -------------------------------------------------------------
// V_FadeAlpha'yı yalnızca R_PolyBlend çağırır (hw+45007: E8, ardından
// mov ebx,eax / test ebx,ebx / jz son) -> cdecl, parametresiz, int döner.
// Kanca o çağrıyı yönlendirir. MinHook işlevin başını yamarken oyunun bütün iş
// parçacıklarını askıya alıyordu; oyun takma sırasında burada kilitlenebiliyordu.
constexpr uintptr_t RVA_FN_V_FADEALPHA  = 0xC2700;
constexpr uintptr_t RVA_CALL_FADEALPHA  = 0x45007;
// screenfade_t: +04 fadeEnd, +0C fadeReset, +10 r,g,b,alpha, +14 bayraklar
constexpr uintptr_t RVA_SCREENFADE      = 0x108B228;
constexpr uintptr_t RVA_CL_TIME         = 0x108B278;

constexpr int ET_TEMPENTITY = 2;

using Fn_AddEntity = int (__cdecl*)(int, void*, const char*);
using Fn_PartDraw  = void(__fastcall*)(void*);   // tek argüman ECX'te: thiscall ile aynı
using Fn_FadeAlpha = int (__cdecl*)();

static Fn_AddEntity o_AddEntity = nullptr;
static Fn_PartDraw  o_PartDraw  = nullptr;
static Fn_FadeAlpha o_FadeAlpha = nullptr;

static void**         g_slot       = nullptr;
static void**         g_draw_slot  = nullptr;
static const uint8_t* g_fade_color = nullptr;
static uintptr_t      g_fade_call  = 0;          // sıfır değilse kanca etkin

int g_dbg_calls   = 0;
int g_dbg_removed = 0;

static bool str_has(const char* s, const char* needle) {
    if (!s || !needle) return false;
    for (int i = 0; s[i]; ++i) {
        int j = 0;
        while (needle[j]) {
            char a = s[i + j]; if (a >= 'A' && a <= 'Z') a += 32;
            char b = needle[j]; if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) break;
            ++j;
        }
        if (!needle[j]) return true;
    }
    return false;
}

// Geçici varlıklarda "smoke" aramak silah dumanını (rifle_smoke, pistol_smoke)
// da silerdi. client+17D0'da bu iki sprite'ı yalnızca duman bombası seçiyor;
// fast_wallpuff1, "fastsprites" açıkken black_smoke'un yerine geçiyor.
static bool is_smoke(int type, const char* modelname) {
    if (type == ET_TEMPENTITY)
        return str_has(modelname, "black_smoke") || str_has(modelname, "fast_wallpuff");
    return str_has(modelname, "smoke");
}

static int __cdecl hk_AddEntity(int type, void* ent, const char* modelname)
{
    g_dbg_calls++;

    if (modelname && modelname[0]) {
        if (cheats::g.no_smoke && is_smoke(type, modelname)) {
            g_dbg_removed++;
            return 0;
        }
        if (cheats::g.no_flash_model && str_has(modelname, "flashbang")) {
            g_dbg_removed++;
            return 0;
        }
    }

    return o_AddEntity ? o_AddEntity(type, ent, modelname) : 1;
}

static void __fastcall hk_PartDraw(void* self)
{
    if (cheats::g.no_smoke) {
        g_dbg_removed++;
        return;
    }
    o_PartDraw(self);
}

static int __cdecl hk_FadeAlpha()
{
    // Orijinal her durumda çalışmalı: kalıcı karartmada bitiş zamanını ilerletiyor.
    const int alpha = o_FadeAlpha();

    // Flash tam beyazdır; ölüm ve harita karartmaları başka renktedir, kalır.
    if (alpha > 0 && cheats::g.no_flash_model &&
        g_fade_color[0] == 255 && g_fade_color[1] == 255 && g_fade_color[2] == 255) {
        g_dbg_removed++;
        return 0;
    }
    return alpha;
}

// -------------------------------------------------------------------------

static bool write_slot(void** slot, void* value) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(slot, value);
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

static bool install_add_entity() {
    const uintptr_t hw = core::mem::module_base("hw.dll");
    if (!hw) { core::log::err("removals: hw.dll yok"); return false; }

    void** slot = reinterpret_cast<void**>(hw + sdk::offsets::hw::RVA_CB_HUD_AddEntity);
    if (*slot == reinterpret_cast<void*>(hk_AddEntity)) return true;
    if (!*slot) {
        core::log::err("removals: HUD_AddEntity slot bos");
        return false;
    }

    o_AddEntity = reinterpret_cast<Fn_AddEntity>(*slot);
    if (!write_slot(slot, reinterpret_cast<void*>(hk_AddEntity))) {
        core::log::err("removals: HUD_AddEntity slotu yazilamadi");
        return false;
    }
    g_slot = slot;
    core::log::info("removals: HUD_AddEntity hooked (slot=%p orig=%p)", slot, o_AddEntity);
    return true;
}

static bool install_smoke_draw() {
    uintptr_t cl = 0; size_t size = 0;
    if (!core::mem::module_range("client.dll", cl, size) ||
        size < RVA_PTR_PARTICLEMAN + sizeof(void*)) {
        core::log::err("removals: client.dll yok ya da beklenen surum degil");
        return false;
    }

    void** vt = reinterpret_cast<void**>(cl + RVA_VT_PART_SMOKE);
    if (vt[2] == reinterpret_cast<void*>(hk_PartDraw)) return true;

    uint8_t expect[] = { 0x8B,0xC1, 0x8B,0x0D,0,0,0,0, 0x50, 0x8B,0x11, 0xFF,0x52,0x2C, 0xC3 };
    const uintptr_t pman = cl + RVA_PTR_PARTICLEMAN;
    memcpy(expect + 4, &pman, 4);

    void* draw = reinterpret_cast<void*>(cl + RVA_FN_PART_DRAW);
    if (vt[0] != reinterpret_cast<void*>(cl + RVA_FN_PART_THINK) || vt[2] != draw ||
        memcmp(draw, expect, sizeof(expect)) != 0) {
        core::log::err("removals: CPartSmokeGrenade beklenen gibi degil, duman bulutuna dokunulmadi");
        return false;
    }

    o_PartDraw = reinterpret_cast<Fn_PartDraw>(draw);
    if (!write_slot(&vt[2], reinterpret_cast<void*>(hk_PartDraw))) {
        core::log::err("removals: CPartSmokeGrenade tablosu yazilamadi");
        return false;
    }
    g_draw_slot = &vt[2];
    core::log::info("removals: duman bulutu hooked (slot=%p orig=%p)", g_draw_slot, draw);
    return true;
}

static bool redirect_call(uintptr_t call, uintptr_t to) {
    DWORD old;
    void* rel = reinterpret_cast<void*>(call + 1);
    if (!VirtualProtect(rel, 4, PAGE_EXECUTE_READWRITE, &old)) return false;
    InterlockedExchange(static_cast<volatile LONG*>(rel), static_cast<LONG>(to - (call + 5)));
    VirtualProtect(rel, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), rel, 4);
    return true;
}

static bool install_fade() {
    if (g_fade_call) return true;

    uintptr_t hw = 0; size_t size = 0;
    if (!core::mem::module_range("hw.dll", hw, size) || size < RVA_CL_TIME + sizeof(double)) {
        core::log::err("removals: hw.dll yok ya da beklenen surum degil");
        return false;
    }

    // push ebp / mov ebp,esp / sub esp,8 / fld fadeReset / fcomp cl.time / mov cl,bayrak
    uint8_t expect[] = { 0x55, 0x8B,0xEC, 0x83,0xEC,0x08, 0xD9,0x05,0,0,0,0,
                         0xDC,0x1D,0,0,0,0, 0x8A,0x0D,0,0,0,0 };
    const uintptr_t reset = hw + RVA_SCREENFADE + 0x0C;
    const uintptr_t time  = hw + RVA_CL_TIME;
    const uintptr_t flags = hw + RVA_SCREENFADE + 0x14;
    memcpy(expect + 8,  &reset, 4);
    memcpy(expect + 14, &time,  4);
    memcpy(expect + 20, &flags, 4);

    const uintptr_t fn = hw + RVA_FN_V_FADEALPHA, call = hw + RVA_CALL_FADEALPHA;
    if (memcmp(reinterpret_cast<const void*>(fn), expect, sizeof(expect)) != 0 ||
        *reinterpret_cast<const uint8_t*>(call) != 0xE8 || core::mem::resolve_rel32(call) != fn) {
        core::log::err("removals: V_FadeAlpha beklenen gibi degil, flash ekranina dokunulmadi");
        return false;
    }

    // Kanca takılır takılmaz çağrılabilir: işaretçiler önce yazılır.
    g_fade_color = reinterpret_cast<const uint8_t*>(hw + RVA_SCREENFADE + 0x10);
    o_FadeAlpha  = reinterpret_cast<Fn_FadeAlpha>(fn);
    if (!redirect_call(call, reinterpret_cast<uintptr_t>(hk_FadeAlpha))) {
        core::log::err("removals: V_FadeAlpha cagrisi yazilamadi");
        return false;
    }
    g_fade_call = call;
    core::log::info("removals: V_FadeAlpha hooked (call=%p orig=%p)",
                    reinterpret_cast<void*>(call), reinterpret_cast<void*>(fn));
    return true;
}

// Parçalar bağımsız: biri kurulamazsa ötekiler yine çalışır.
bool install() {
    const bool add   = install_add_entity();
    const bool smoke = install_smoke_draw();
    const bool fade  = install_fade();
    return add && smoke && fade;
}

// o_* işaretçileri bilerek silinmez: oyun iş parçacığı o anda kancanın içinde
// olabilir.
void remove() {
    if (g_fade_call && redirect_call(g_fade_call, reinterpret_cast<uintptr_t>(o_FadeAlpha)))
        g_fade_call = 0;
    if (g_draw_slot && write_slot(g_draw_slot, reinterpret_cast<void*>(o_PartDraw)))
        g_draw_slot = nullptr;
    if (g_slot && write_slot(g_slot, reinterpret_cast<void*>(o_AddEntity)))
        g_slot = nullptr;
}

} // namespace hooks::removals
