// =========================================================================
//  X-RAY CHAMS — client.dll StudioDrawPlayer hook'u ile.
//
//  KEŞİF YOLU (hepsi canlı process'ten doğrulandı):
//   1) hw.dll R_DrawStudioModel/R_DrawPlayerModel MinHook detour'ları kuruldu
//      ama HİÇ çağrılmadı (install=3, calls=0).
//      → CS 1.6'da studio rendering'i hw.dll DEĞİL client.dll yapıyor.
//   2) HUD_AddEntity (cldll slot 20) hook'u çalıştı (calls>0, hits>0) ve
//      entity'ye yazılan rendermode/renderamt GÖRSEL ETKİ YAPTI
//      (TransAdd: amt=1 görünmez, amt=255 beyaz/hayalet) — ama rendercolor
//      studio modele uygulanmıyor (renk texture'dan geliyor).
//   3) client.dll bellek taraması: r_studio_interface_t tek adayla bulundu
//      (client.dll+0xE9928): {version=1, StudioDrawModel, StudioDrawPlayer}.
//
//  YÖNTEM: interface'teki StudioDrawPlayer pointer'ını değiştirip düşman
//  oyuncuyu İKİ GEÇİŞTE çizdiriyoruz:
//    Geçiş 1  glDepthFunc(GL_GREATER) + rendermode=TransAdd → sadece DUVAR
//             ARKASINDA kalan pikseller, parlak hayalet olarak görünür (x-ray).
//    Geçiş 2  glDepthFunc(GL_LEQUAL) + orijinal rendermode → normal görünüm.
//  Sonuç: düşman duvar arkasındayken duvardan parlak siluet olarak görünür,
//  açıktayken normal çizilir.
// =========================================================================
#include "hooks.h"
#include "../core/logger.h"
#include "../sdk/offsets.h"
#include "../features/cheats.h"
#include "../sdk/playerinfo.h"
#include "../sdk/bonecache.h"
#include "../sdk/entity_life.h"

#include <windows.h>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace hooks::chams {

// ---- Debug sayaçları (menü → Debug) ----
int g_dbg_calls = 0;
int g_dbg_hits  = 0;

// ---- client.dll StudioDrawPlayer ----
//   int __cdecl StudioDrawPlayer(int flags, entity_state_t* pplayer)
using Fn_DrawPlayer = int(__cdecl*)(int, void*);
static Fn_DrawPlayer o_DrawPlayer = nullptr;
static void**        g_slot       = nullptr;   // interface +8

// ---- client.dll StudioSetupBones (vtable[6]) ----
//   void __thiscall StudioSetupBones(void)
//
// NE DEGISTI (kafa yerine govdeye kilitlenme):
//   Eski kod capture()'i o_DrawPlayer DONUSUNDE cagiriyordu. Ama
//   StudioDrawPlayer icinde, cizimden sonra oyuncunun silahi icin
//   StudioMergeBones(weaponmodel) calisir ve GLOBAL bonetransform
//   dizisindeki bazi slotlari silah kemikleriyle ezer. p_ak47 gibi
//   modellerin 7. kemigi "Bip01 R Clavicle" oldugu icin bonetransform[7]
//   (kafa hitbox'inin kemigi "Bip01 Head") sag koprucuk kemi yolunun
//   matrisini aliyordu. Sonuc: "kafa" noktasi omuz hizasinda (~dz +14)
//   ve kol animasyonuyla oynak. Artik kemikler StudioSetupBones
//   DONUSUNDE, yani daha StudioMergeBones calismadan yakalaniyor.
using Fn_SetupBones = void(__thiscall*)(void*);
static Fn_SetupBones o_SetupBones    = nullptr;
static void**        g_vtbl_slot     = nullptr;
static int           s_capture_idx   = 0;
static uintptr_t     s_capture_hw    = 0;
static const uint8_t* s_capture_state = nullptr;   // o oyuncunun paketteki ham durumu

// hk_DrawPlayer icindeki o_DrawPlayer cagrisi boyunca kemik yakalamayi acar.
// (Ayni iş parcacigi icindeki StudioSetupBones donusu capture() cagirir.)
struct CaptureArm {
    CaptureArm(uintptr_t hw, int idx, const void* state) {
        s_capture_hw    = hw;
        s_capture_idx   = idx;
        s_capture_state = static_cast<const uint8_t*>(state);
    }
    ~CaptureArm() { s_capture_idx = 0; s_capture_hw = 0; s_capture_state = nullptr; }
};

// ---- takim: ONBELLEKTEN (sdk::pinfo) ----
//  ESKI HALI: her cizim cagrisinda pfnGetPlayerInfo'yu IKI kez cagiriyordu
//  (hedef + yerel oyuncu). StudioDrawPlayer her oyuncu icin her karede
//  calistigi icin bu, ESP tarafinda kaldirdigimiz maliyeti geri getiriyordu.
static int get_team(uintptr_t hw, int idx) {
    return sdk::pinfo::get(hw, idx).team;
}

// Sunucudaki duruş nişan için gerekir: hedef olabilecek oyuncuda, paket başına bir kez.
static bool wants_server_pose(uintptr_t hw, int idx, const uint8_t* ent) {
    using cheats::g;
    if (!g.legitbot && !g.aimbot && !g.rage) return false;
    if (!sdk::bones::needs_hit(hw, idx) || sdk::player_entity_dead(ent)) return false;
    const int me = *reinterpret_cast<int*>(hw + sdk::offsets::hw::RVA_CL_PLAYERNUM) + 1;
    return (g.legitbot && !g.lgt_team_filter) ||
           sdk::pinfo::is_enemy(get_team(hw, me), get_team(hw, idx));
}

// -------------------------------------------------------------------------
//  Mermi ekrandaki modele değil, sunucunun kurduğu iskelete sayılır. İkisi üç
//  yerde ayrılır (sunucu: mp.dll 0x5BE80, ReGameDLL'de de aynı):
//    * Gövde yönü: oyun bunu paketten almaz, kendi tahmin eder (client.dll
//      0x48730). Duran oyuncuda 90 dereceye kadar yanılır, kafa 10 birime kadar
//      yana kayar. Sunucudaki yön paketteki blending[0]'dan çıkar.
//    * Bacaklar: sunucu yürüyüş dizisinin hep ilk karesini kullanır. Havadaki
//      oyuncunun kafası bu yüzden ekrandakinden 9 birime kadar aşağıdadır.
//    * Geçiş: sunucu dizi değişimini yumuşatmaz.
//  Oyunun kendi işlevi bu değerlerle bir kez daha çağrılır, sonra her şey eski
//  hâline döner. shown: işlevin ilk çağrısından önceki blending[0].
// -------------------------------------------------------------------------
static void server_pose(uint8_t* self, uintptr_t hw, int idx, const uint8_t* state, uint8_t shown) {
    namespace E = sdk::offsets::hw::entity;
    namespace C = sdk::offsets::client;
    constexpr int HDR_BONES = 140, HDR_NUMSEQ = 164, HDR_SEQINDEX = 168,
                  SEQ_SIZE = 176, SEQ_NUMBLENDS = 120, MAX_BONES = 128, GAIT_WALK = 3;
    constexpr int STATE_YAW = 32, STATE_BLENDING = 108;      // entity_state_t

    uint8_t* ent  = *reinterpret_cast<uint8_t**>(self + C::OFF_SMR_ENTITY);
    uint8_t* info = *reinterpret_cast<uint8_t**>(self + C::OFF_SMR_PLAYER_INFO);
    uint8_t* hdr  = *reinterpret_cast<uint8_t**>(self + C::OFF_SMR_STUDIOHDR);
    float**  mats = reinterpret_cast<float**>(self + C::OFF_SMR_BONES);
    if (!ent || !info || !hdr || !mats[0] || !mats[1]) return;
    const int bones = *reinterpret_cast<const int*>(hdr + HDR_BONES);
    const int seq   = *reinterpret_cast<const int*>(ent + E::curstate_sequence);
    if (bones < 1 || bones > MAX_BONES || seq < 0 ||
        seq >= *reinterpret_cast<const int*>(hdr + HDR_NUMSEQ)) return;

    int&     interp   = *reinterpret_cast<int*>(self + C::OFF_SMR_DO_INTERP);
    float&   gait     = *reinterpret_cast<float*>(info + C::OFF_PI_GAITFRAME);
    float&   frame    = *reinterpret_cast<float*>(ent + E::latched_prevframe);
    uint8_t* blend    = ent + E::curstate_blending;
    uint8_t& seqblend = ent[E::latched_prevseqblending];

    static float s_mats[2][MAX_BONES * 12];
    const size_t  size = static_cast<size_t>(bones) * 48;
    const int     was_interp = interp;
    const float   was_gait = gait, was_frame = frame;
    const uint8_t was_blend[2] = { blend[0], blend[1] }, was_seqblend = seqblend;
    for (int k = 0; k < 2; ++k) memcpy(s_mats[k], mats[k], size);

    // Paketteki değer 255 - (127 + 128 * (bakış - gövde) / 90)'dır, 0..255'e kırpılı.
    // Yalnız 9 karışımlı dizilerde bu anlama gelir. İkisi de aynı uca kırpıldıysa
    // fark bilinmez, ekrandaki yön kalır.
    const uint8_t* sent = state + STATE_BLENDING;
    const int blends = *reinterpret_cast<const int*>(
        hdr + *reinterpret_cast<const int*>(hdr + HDR_SEQINDEX) + seq * SEQ_SIZE + SEQ_NUMBLENDS);
    float turn = 0.f;
    int   mix  = shown;
    const int gait_seq = *reinterpret_cast<const int*>(info + C::OFF_PI_GAITSEQUENCE);
    if (blends == 9 && gait_seq && (sent[0] || sent[1])) {
        if (sent[0] != shown || (shown > 0 && shown < 255)) {
            const float body = *reinterpret_cast<const float*>(state + STATE_YAW) -
                               (127.5f - sent[0]) * (90.f / 128.f);
            turn = remainderf(body - *reinterpret_cast<const float*>(info + C::OFF_PI_GAITYAW), 360.f);
        }
        mix      = sent[0];
        blend[1] = sent[1];
    }
    // Yavaş yürüyüşte istemci karışımı 26 azaltır, sunucu azaltmaz.
    if (gait_seq == GAIT_WALK) mix += 26;
    blend[0] = static_cast<uint8_t>(mix < 255 ? mix : 255);
    interp   = 0;
    gait     = 0.f;

    o_SetupBones(self);
    sdk::bones::capture_hit(hw, idx, turn);

    for (int k = 0; k < 2; ++k) memcpy(mats[k], s_mats[k], size);
    interp   = was_interp;
    gait     = was_gait;
    frame    = was_frame;
    blend[0] = was_blend[0];
    blend[1] = was_blend[1];
    seqblend = was_seqblend;
}

static void __fastcall hk_SetupBones(void* self, void* /*edx*/) {
    if (!o_SetupBones) return;
    const uintptr_t hw    = s_capture_hw;
    const int       idx   = s_capture_idx;
    const uint8_t*  state = s_capture_state;
    if (idx < 1 || !hw || !state) { o_SetupBones(self); return; }

    auto*          smr = static_cast<uint8_t*>(self);
    const uint8_t* ent = *reinterpret_cast<uint8_t**>(smr + sdk::offsets::client::OFF_SMR_ENTITY);
    const bool     pose  = ent && wants_server_pose(hw, idx, ent);
    const uint8_t  shown = pose ? ent[sdk::offsets::hw::entity::curstate_blending] : 0;
    o_SetupBones(self);
    sdk::bones::capture(hw, idx);
    if (pose) server_pose(smr, hw, idx, state, shown);
}

// ---- opengl32 glDepthFunc ----
using PFN_glDepthFunc = void(__stdcall*)(unsigned int);
using PFN_glDepthMask = void(__stdcall*)(unsigned char);
static PFN_glDepthFunc p_glDepthFunc = nullptr;
static PFN_glDepthMask p_glDepthMask = nullptr;

// entity_state_t render alanları (cl_entity_t tabanlı; curstate = 0x2B0)
//   CANLI DOĞRULANDI: renderamt@0x2FC, renderfx@0x304 (hw.dll disasm)
static constexpr uintptr_t OFF_RENDERMODE  = 0x2F8;
static constexpr uintptr_t OFF_RENDERAMT   = 0x2FC;
static constexpr uintptr_t OFF_RENDERCOLOR = 0x300;
static constexpr uintptr_t OFF_RENDERFX    = 0x304;

// pplayer (entity_state_t) + 4 = entity index (1-based)
//   R_DrawPlayerModel disasm: mov ecx,[pplayer+4]; dec ecx → 0-based index
static constexpr uintptr_t OFF_PS_NUMBER = 0x4;

// GoldSrc sabitleri
static constexpr int kRenderNormal      = 0;
static constexpr int kRenderTransColor  = 1;
static constexpr int kRenderGlow        = 3;
static constexpr int kRenderTransAdd    = 5;
static constexpr int kRenderFxGlowShell = 19;   // client.dll 0x19696CD: cmp ecx, 13h

// hw.dll r_blend (float). GL_SetRenderMode ve StudioDrawPoints saydamligi
// renderamt'tan degil buradan okur; opak listede motor bunu 1.0'da tutar
// (0x1D449EE). Yalniz renderamt yazinca "Yogunluk" ayari etkisiz kaliyordu.
static constexpr uintptr_t RVA_R_BLEND = 0xA32418;

// Motorun glDepthMask isaretcisi. Model cizimi maskeyi kendisi yeniden acar
// (GL_SetRenderMode 0x1D88352, golge 0x1D88376); GL_GREATER ile derinlik
// yazilinca 2. gecis duvarin arkasindaki modeli de normal ciziyordu.
static constexpr uintptr_t RVA_QGL_DEPTHMASK = 0xA920D0;
static void __stdcall no_depth_mask(unsigned char) {}

static constexpr int STUDIO_EVENTS = 2;

static constexpr unsigned int GL_LEQUAL_  = 0x0203;
static constexpr unsigned int GL_GREATER_ = 0x0204;

static bool g_in = false;   // reentrancy guard

static int __cdecl hk_DrawPlayer(int flags, void* pplayer) {
    g_dbg_calls++;

    // hw.dll surec boyunca yuklu; her cizimde loader kilidine girme.
    static uintptr_t s_hw = 0;
    if (!s_hw) s_hw = reinterpret_cast<uintptr_t>(GetModuleHandleA("hw.dll"));
    const uintptr_t hw = s_hw;

    using namespace sdk::offsets::hw;

    // ---------------------------------------------------------------------
    //  Entity index'i ÖNDEN çöz.
    //
    //  Bone yakalaması chams KAPALI olsa da çalışmak zorundadır: ragebot'un
    //  gerçek hitbox hedefi bu veriye bağlı ve kullanıcı chams'i kapatabilir.
    //  Bu yüzden orijinal çağrı hangi daldan geçerse geçsin CaptureArm ile
    //  yakalama açık tutulur.
    //
    //  Bone'lar o_DrawPlayer İÇİNDE kurulur (client.dll StudioDrawPlayer →
    //  vtable[6] StudioSetupBones → hw+0xA8EC40). Yakalama, kancalı
    //  StudioSetupBones DÖNÜŞÜNDE yapılır; çünkü aynı çizim çağrısının
    //  sonunda StudioMergeBones(silah) global kemik dizisinin bir kısmını
    //  ezer (bkz. hk_SetupBones üstündeki açıklama). DrawPlayer dönüşünde
    //  yakalamak YANLIŞ (silah kemigi) veri okur.
    // ---------------------------------------------------------------------
    int idx = -1;
    if (pplayer && hw) {
        int n = *reinterpret_cast<int*>(reinterpret_cast<uint8_t*>(pplayer) + OFF_PS_NUMBER);
        int maxc = *reinterpret_cast<int*>(hw + RVA_CL_MAXCLIENTS);
        if (maxc <= 0 || maxc > 32) maxc = 32;
        if (n >= 1 && n <= maxc) idx = n;
    }

    if (!hw || !pplayer || idx < 0) return o_DrawPlayer(flags, pplayer);
    if (g_in)                       return o_DrawPlayer(flags, pplayer);

    // Tek geçiş (chams uygulanmayan dallar). Kemik yakalama, çağrı sırasında
    // hk_SetupBones tarafından yapılır.
    auto single_pass = [&]() -> int {
        CaptureArm arm(hw, idx, pplayer);
        return o_DrawPlayer(flags, pplayer);
    };

    int local_idx = *reinterpret_cast<int*>(hw + RVA_CL_PLAYERNUM) + 1;
    if (idx == local_idx) return o_DrawPlayer(flags, pplayer);  // kendi bone'umuz gerekmez

    if (!cheats::g.esp_chams) return single_pass();

    if (!cheats::g.esp_chams_all) {
        int t = get_team(hw, idx);
        int lt = get_team(hw, local_idx);
        if (!sdk::pinfo::is_enemy(lt, t)) return single_pass();
    }

    auto* ents = *reinterpret_cast<uint8_t**>(hw + RVA_CL_ENTITIES_PTR);
    if (!ents) return single_pass();
    uint8_t* e = ents + (size_t)idx * 3000;

    // Ceset duvar arkasindan boyanmaz.
    if (sdk::player_entity_dead(e)) return single_pass();

    g_dbg_hits++;

    int amt = cheats::g.esp_chams_amt;
    if (amt < 1)   amt = 1;
    if (amt > 255) amt = 255;

    int* rmode = reinterpret_cast<int*>(e + OFF_RENDERMODE);
    int* ramt  = reinterpret_cast<int*>(e + OFF_RENDERAMT);
    int* rfx   = reinterpret_cast<int*>(e + OFF_RENDERFX);
    uint8_t* rc = e + OFF_RENDERCOLOR;

    int save_mode = *rmode, save_amt = *ramt, save_fx = *rfx;
    uint8_t s_r = rc[0], s_g = rc[1], s_b = rc[2];

    g_in = true;
    CaptureArm arm(hw, idx, pplayer);   // iki geçişte de StudioSetupBones dönüşü yakalar

    // ---- Geçiş 1: DUVAR ARKASI pikseller (x-ray) ----
    //  Depth YAZMA kapatılır: bu geçiş sadece okumalı. Açık bırakılırsa
    //  duvar arkasındaki siluet derinlik tamponunu bozuyor ve ardından
    //  çizilen nesnelerde artefakt oluşuyordu.
    auto* blend    = reinterpret_cast<float*>(hw + RVA_R_BLEND);
    auto* qgl_mask = reinterpret_cast<PFN_glDepthMask*>(hw + RVA_QGL_DEPTHMASK);
    const float           save_blend = *blend;
    const PFN_glDepthMask save_mask  = *qgl_mask;

    if (p_glDepthMask) p_glDepthMask(0);
    if (p_glDepthFunc) p_glDepthFunc(GL_GREATER_);
    *qgl_mask = no_depth_mask;
    *blend    = amt / 255.f;
    switch (cheats::g.esp_chams_mode) {
        case 1:  *rmode = kRenderTransColor; *ramt = amt; *rfx = 0; break;
        case 3:  *rmode = kRenderGlow;       *ramt = amt; *rfx = 0; break;
        case 0:  *rmode = kRenderNormal;     *ramt = amt; *rfx = kRenderFxGlowShell; break;
        default: *rmode = kRenderTransAdd;   *ramt = amt; *rfx = 0; break;  // 2 = TransAdd
    }
    rc[0] = 255; rc[1] = 40; rc[2] = 40;   // yalniz GlowShell okur (hw 0x1D82379)
    // Model olaylari (namlu alevi) yalniz 2. geciste islensin, iki kez degil.
    o_DrawPlayer(flags & ~STUDIO_EVENTS, pplayer);

    *qgl_mask = save_mask;
    *blend    = save_blend;

    // ---- Geçiş 2: GÖRÜNÜR pikseller (normal görünüm) ----
    if (p_glDepthMask) p_glDepthMask(1);
    if (p_glDepthFunc) p_glDepthFunc(GL_LEQUAL_);
    *rmode = save_mode; *ramt = save_amt; *rfx = save_fx;
    rc[0] = s_r; rc[1] = s_g; rc[2] = s_b;
    int ret = o_DrawPlayer(flags, pplayer);

    if (p_glDepthFunc) p_glDepthFunc(GL_LEQUAL_);
    g_in = false;
    return ret;
}

bool install() {
    uintptr_t cl = reinterpret_cast<uintptr_t>(GetModuleHandleA("client.dll"));
    if (!cl) { core::log::err("chams::install: client.dll yok"); return false; }

    HMODULE gl = GetModuleHandleA("opengl32.dll");
    if (gl) {
        p_glDepthFunc = reinterpret_cast<PFN_glDepthFunc>(GetProcAddress(gl, "glDepthFunc"));
        p_glDepthMask = reinterpret_cast<PFN_glDepthMask>(GetProcAddress(gl, "glDepthMask"));
    }
    if (!p_glDepthFunc) core::log::err("chams: glDepthFunc yok (x-ray calismaz)");

    using namespace sdk::offsets::client;
    uintptr_t iface = cl + RVA_STUDIO_IFACE;

    // Sağlık kontrolü: version==1 ve iki fn ptr client.dll içinde olmalı.
    int ver = *reinterpret_cast<int*>(iface);
    void* dm = *reinterpret_cast<void**>(iface + OFF_IFACE_DRAW_MODEL);
    void* dp = *reinterpret_cast<void**>(iface + OFF_IFACE_DRAW_PLAYER);
    if (ver != 1 || !dm || !dp) {
        core::log::err("chams: studio iface dogrulanamadi (ver=%d dm=%p dp=%p)", ver, dm, dp);
        return false;
    }

    g_slot = reinterpret_cast<void**>(iface + OFF_IFACE_DRAW_PLAYER);
    if (*g_slot == reinterpret_cast<void*>(hk_DrawPlayer)) {
        core::log::info("chams: already hooked, skip");
        return true;
    }
    o_DrawPlayer = reinterpret_cast<Fn_DrawPlayer>(*g_slot);

    DWORD old;
    if (!VirtualProtect(g_slot, sizeof(void*), PAGE_READWRITE, &old)) {
        core::log::err("chams: VirtualProtect basarisiz");
        return false;
    }
    *g_slot = reinterpret_cast<void*>(hk_DrawPlayer);
    VirtualProtect(g_slot, sizeof(void*), old, &old);

    core::log::info("chams: StudioDrawPlayer hooked (slot=%p orig=%p)", g_slot, o_DrawPlayer);

    // --- StudioSetupBones vtable hook: temiz (oyuncu) kemik matrisleri ---
    //  Nesnenin vptr'ini okuyup vtable[6]'yi (StudioSetupBones) kendi
    //  detour'umuza ceviriyoruz. Dogrulama: vptr beklenen vtable'a ve
    //  vtable[6] beklenen fonksiyona esit olmali; degilse dokunmuyoruz
    //  (kemik yakalama kapali kalir -> aim origin+Z tahminine duser).
    uintptr_t vptr = *reinterpret_cast<uintptr_t*>(cl + RVA_STUDIO_OBJECT);
    if (vptr != cl + RVA_STUDIO_VTABLE) {
        core::log::err("chams: StudioModelRenderer vtable uyusmuyor (vptr=%p)",
                       reinterpret_cast<void*>(vptr));
        return true;
    }
    g_vtbl_slot = reinterpret_cast<void**>(vptr) + (OFF_VT_SETUPBONES / sizeof(void*));
    if (*g_vtbl_slot != reinterpret_cast<void*>(cl + RVA_STUDIO_SETUPBONES)) {
        core::log::err("chams: vtable[6]=%p beklenen=%p — SetupBones hook yok",
                       *g_vtbl_slot,
                       reinterpret_cast<void*>(cl + RVA_STUDIO_SETUPBONES));
        g_vtbl_slot = nullptr;
        return true;
    }
    o_SetupBones = reinterpret_cast<Fn_SetupBones>(*g_vtbl_slot);
    if (!VirtualProtect(g_vtbl_slot, sizeof(void*), PAGE_READWRITE, &old)) {
        core::log::err("chams: SetupBones VirtualProtect basarisiz");
        g_vtbl_slot = nullptr;
        o_SetupBones = nullptr;
        return true;
    }
    *g_vtbl_slot = reinterpret_cast<void*>(hk_SetupBones);
    VirtualProtect(g_vtbl_slot, sizeof(void*), old, &old);
    core::log::info("chams: StudioSetupBones hooked (vtbl_slot=%p orig=%p)",
                    g_vtbl_slot, reinterpret_cast<void*>(o_SetupBones));
    return true;
}

void remove() {
    if (g_vtbl_slot && o_SetupBones) {
        DWORD old;
        VirtualProtect(g_vtbl_slot, sizeof(void*), PAGE_READWRITE, &old);
        *g_vtbl_slot = reinterpret_cast<void*>(o_SetupBones);
        VirtualProtect(g_vtbl_slot, sizeof(void*), old, &old);
        g_vtbl_slot = nullptr;
    }
    if (g_slot && o_DrawPlayer) {
        DWORD old;
        VirtualProtect(g_slot, sizeof(void*), PAGE_READWRITE, &old);
        *g_slot = reinterpret_cast<void*>(o_DrawPlayer);
        VirtualProtect(g_slot, sizeof(void*), old, &old);
        g_slot = nullptr;
    }
}

} // namespace hooks::chams
