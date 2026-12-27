// =========================================================================
//  CL_CreateMove hook  —  cldll_func_t slot 14 (RVA 0x122ED98).
//
//  Çağrı: void CL_CreateMove(float frametime, usercmd_t* cmd, int active)
//
//  Her tick'te:
//    - orijinal CL_CreateMove'u çağır (cmd'yi oyuncu input'uyla doldurur)
//    - cheats.g ayarlarına göre cmd->viewangles / cmd->buttons'u düzenle
//
//  Silent aimbot = sadece cmd->viewangles'ı değiştir, cl.viewangles sabit.
//  Server shot registration cmd->viewangles üzerinden yapılır → hit atar,
//  kullanıcının ekranda gördüğü view değişmez.
//
//  !!! DÜZELTME NOTLARI (silent aim fix) !!!
//    1) Hedef seçimi artık CROSSHAIR'e en yakın düşman (hem silent hem
//       normal). Eski kod silent'ta global en yakını seçip merminin yönünü
//       baktığın bottan başkasına çeviriyordu.
//    2) PM_TraceLine ile görünürlük kontrolü — duvar arkasına kilitlenmez.
//    3) Velocity "lead" KALDIRILDI. CS 1.6 hitscan + lag-comp; ileri tahmin
//       çifte telafi yapıp ıskalatıyordu.
//    4) Hitbox Z'leri origin-merkez referansına göre düzeltildi (hull ±36),
//       varsayılan göğüs (çömelmeye dayanıklı).
//    5) Punchangle telafisi tick başında alınan snapshot'la yapılır.
//    6) GÖZ YÜKSEKLİĞİ pmove->view_ofs.z'den okunur (ayakta 17, çömelikte 12).
//    7) SİLENT SNAP: silent modda smoothing UYGULANMAZ. Eski kod ateş
//       tick'inde bile açıyı kısmi (k<1) düzeltiyordu; hedefe hiç oturmuyordu.
//    8) Hitbox Z artık çömelmiş oyuncuda yarıya ölçeklenir (hull ±36 → ±18).
//    9) Sadece gerçek oyuncular (team 1/2) hedef alınır; bomba/el bombası/
//       silah gibi team=0 entity'ler aimbot'u çalamaz.
// =========================================================================
#include "../core/logger.h"
#include "../sdk/offsets.h"
#include "../sdk/shared_random.h"
#include "../features/cheats.h"
#include "../sdk/playerinfo.h"
#include "../sdk/bonecache.h"
#include "../sdk/entity_life.h"
#include "../sdk/hitbox_fallback.h"
#include "../sdk/localview.h"
#include "../sdk/trace.h"
#include "../features/bullet.h"
#include "../features/legitbot.h"
#include "../features/autostrafe.h"
#include "prediction.h"

#include <windows.h>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace hooks::createmove {

using Fn = void(__cdecl*)(float frametime, void* cmd, int active);

static Fn      o_fn   = nullptr;
static void**  g_slot = nullptr;

// usercmd_t field offsets (HLSDK standard, verified for CS 1.6)
//   short  lerp_msec   @ 0
//   byte   msec        @ 2
//   byte   pad         @ 3
//   vec3_t viewangles  @ 4   (3 float)
//   float  forwardmove @ 16
//   float  sidemove    @ 20
//   float  upmove      @ 24
//   byte   lightlevel  @ 28
//   byte   pad         @ 29
//   ushort buttons     @ 30
//   byte   impulse     @ 32
//   byte   weaponselect@ 33
//   int    impact_idx  @ 36
//   vec3_t impact_pos  @ 40
static constexpr size_t CMD_VIEWANGLES  = 4;
static constexpr size_t CMD_FORWARDMOVE = 16;
static constexpr size_t CMD_SIDEMOVE    = 20;
static constexpr size_t CMD_UPMOVE      = 24;
static constexpr size_t CMD_BUTTONS     = 30;

// IN_* button bit masks (HLSDK)
static constexpr uint16_t IN_ATTACK = 1 << 0;
static constexpr uint16_t IN_JUMP   = 1 << 1;
static constexpr uint16_t IN_DUCK   = 1 << 2;

static constexpr float PI_F = 3.14159265358979f;
static constexpr float D2R  = PI_F / 180.f;
static constexpr float R2D  = 180.f / PI_F;

static float wrap180(float a) {
    while (a >  180.f) a -= 360.f;
    while (a < -180.f) a += 360.f;
    return a;
}

// =========================================================================
//  KÜÇÜK RNG — insanlaştırma için. Oyun thread'inde çağrılır, kilit gerekmez.
//  rand()/srand() CRT kilidine girmemek için kendi xorshift'imiz.
// =========================================================================
static uint32_t s_rng_state  = 0x9E3779B9u;
static bool     s_rng_seeded = false;

static inline uint32_t rnd_u32() {
    if (!s_rng_seeded) {
        s_rng_state ^= GetTickCount();
        s_rng_seeded = true;
    }
    uint32_t x = s_rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng_state = x;
    return x;
}

static inline float rnd_f(float lo, float hi) {
    const float t = (rnd_u32() >> 8) * (1.0f / 16777216.0f);
    return lo + (hi - lo) * t;
}

// =========================================================================
//  HAREKET DÜZELTMESİ — yaw değişince forwardmove/sidemove dünyada aynı
//  yönü göstersin diye döndür. (Eski bloğun birebir aynısı; artık hem hedefe
//  giderken hem geri dönerken kullanılıyor.)
// =========================================================================
static void rotate_movement(float old_yaw, float new_yaw, float* fwd, float* sdm) {
    if (*fwd == 0.f && *sdm == 0.f) return;

    const float oy = old_yaw * D2R;
    const float ny = new_yaw * D2R;
    const float co = cosf(oy), so = sinf(oy);
    const float cn = cosf(ny), sn = sinf(ny);

    const float fm = *fwd;
    const float sm = *sdm;
    const float wx = fm*co + sm*so;
    const float wy = fm*so - sm*co;

    *fwd = wx*cn + wy*sn;
    *sdm = wx*sn - wy*cn;
}

// =========================================================================
//  SERT KOMUT SINIRI — ReAimDetector SENS eşiği 8°.
//
//  aim_max_step tek başına 6° olsa da aynı tick'e üç şey birden biner:
//    + hedefe doğru atılan adım (6°)
//    + insan titremesi (jitter)
//    + punchangle telafisi (sprey sırasında tick başına 1-2°)
//  Toplam sıçrama 8°'yi aşarsa plugin "warn" sayar. Burada komutun
//  GERÇEK toplam deltası (pitch+yaw vektörü) sert bir tavana kırpılır;
//  hedefe bir sonraki tick'te devam edilir. Görünürde sadece çok hafif
//  bir yavaşlama olur, ışınlanma asla.
// =========================================================================
static float s_last_cmd_pitch = 0.f;
static float s_last_cmd_yaw   = 0.f;
static bool  s_have_last_cmd  = false;

static void cap_cmd_delta(float* p, float* y, float cap) {
    if (!s_have_last_cmd) {
        s_last_cmd_pitch = *p;
        s_last_cmd_yaw   = *y;
        s_have_last_cmd  = true;
        return;
    }
    if (cap < 1.f) cap = 1.f;

    float dp = wrap180(*p - s_last_cmd_pitch);
    float dy = wrap180(*y - s_last_cmd_yaw);
    float d  = sqrtf(dp*dp + dy*dy);
    if (d > cap && d > 0.0001f) {
        const float k = cap / d;
        *p = wrap180(s_last_cmd_pitch + dp * k);
        *y = wrap180(s_last_cmd_yaw   + dy * k);
    }
    s_last_cmd_pitch = *p;
    s_last_cmd_yaw   = *y;
}

// =========================================================================
//  Takım bilgisi artık ÖNBELLEKTEN gelir (sdk::pinfo).
//  Eskiden pick_aim_target her entity için her tick pfnGetPlayerInfo
//  çağırıyordu → 32 motor çağrısı × tick. Artık slot başına ~4 Hz.
// =========================================================================
static int team_from_pinfo(uintptr_t hw, int idx) {
    return sdk::pinfo::get(hw, idx).team;
}

// Son kilitli hedef (target lock için)
static int   g_locked_idx   = -1;
static int   g_lock_frames  = 0;    // ne kadar süredir kilitli (max tutmak için)

// =========================================================================
//  SESSİZ NİŞAN DURUMU — sunucuya giden açı artık tick'ler arasında taşınır.
//
//  ESKİ DAVRANIŞ (yakalanma sebebi):
//      hedef bulunduğu tick  → cmd->viewangles = hedef (ör. 60° dönüş)
//      sonraki tick          → tekrar kullanıcının açısı (60° geri)
//  Sunucu tam olarak "snap + snap-back" görüyordu. Bu, silent aim'in en net
//  ve en kolay yakalanan imzası.
//
//  YENİ DAVRANIŞ:
//      s_sent_* hedefe tick başına en fazla aim_max_step yaklaşır, hedefte
//      KALIR; hedef kaybolunca yine yumuşakça kullanıcının görüşüne döner.
//      Ateş yalnızca s_sent_* hedefe aim_fire_tol kadar yaklaştığında çıkar.
// =========================================================================
static float s_sent_pitch   = 0.f;   // sunucuya gönderilen son pitch
static float s_sent_yaw     = 0.f;   // sunucuya gönderilen son yaw
static bool  s_aim_engaged  = false; // şu an açıyı biz mi yönetiyoruz
static bool  s_aim_silent   = true;  // bu angajman silent modda mı başladı
static int   s_aim_target   = -1;    // angajmandaki hedef entity
static int   s_aim_hold     = 0;     // hedef değişiminde insan tepki süresi
static int   s_pending_fire = 0;     // kullanıcının ateşi hizalanmayı bekliyor
static int   s_lost_ticks   = 0;     // hedef kaç tick'tir yok

// Hitbox fallback noktası (bone cache yoksa) artık sdk/hitbox_fallback.h'de:
// MDL FK + canlı bone verisi kafa merkezini hem ayakta hem çömelikte
// origin + ~20 veriyor (eski 28*0.5 = +14 çömelikte gövdeye gidiyordu).
// Nokta ayrıca entity açılarıyla döndürülür (kafa gövde merkezinden önde).

// =========================================================================
//  AIM PROFİLİ
//
//  Legit aimbot ile ragebot AYNI kodu paylaşır, yalnızca bu parametrelerle
//  ayrışır. İki ayrı aim implementasyonu tutmak yerine tek yol + profil:
//  burada yapılan her düzeltme iki moda da uygular.
// =========================================================================
struct AimParams {
    float fov       = 180.f;  // arama konisi; >= 180 ise koni kontrolü KAPALI
    int   hitbox    = 0;      // tarama kapalıyken kullanılacak sabit hitbox (0=Head)
    bool  wallcheck = true;   // kapalı (duvar arkası) nokta hedef alınmasın
    bool  scan      = false;  // multipoint: head→chest→pelvis→feet
    int   priority  = 0;      // 0 = crosshair açısı, 1 = en yakın mesafe
    bool  sticky    = true;   // kilitli hedefe sadık kal (wobble önleme)
    bool  use_bones = false;  // aim noktası = gerçek studio hitbox × bone matrisi
    int   prefer_idx = -1;    // bu entity'ye skor avantajı ver (hedef hoplama)
    float prefer_bonus = 0.f; // derece cinsinden avantaj (priority=0 için)
};

// Kemik verisi bu yaştan eskiyse kullanılmaz (saniye). Oyuncu o kare
// çizilmediyse (PVS/frustum dışı) veri bayatlar → origin+Z tahminine düşülür.
static constexpr float BONE_MAX_AGE = 0.25f;

// =========================================================================
//  Aimbot hedef seçimi — FOV / hitbox / duvar kontrolü AimParams'tan gelir.
//
//  RAGE İÇİN EKLENEN İKİ DAVRANIŞ:
//
//   1) HITBOX TARAMASI (P.scan)
//      Tek sabit hitbox + duvar kontrolü, kafası kapalı ama göğsü açık
//      düşmanı TAMAMEN reddediyordu. Tarama açıkken head→chest→pelvis→feet
//      sırayla denenir ve GÖRÜNÜR olan ilk nokta hedef alınır.
//      Nokta değişince açı da değişir; bu yüzden görünürlük testi aim
//      NOKTASININ KENDİSİNE yapılır, gövde merkezine değil.
//
//   2) TAM FOV (P.fov >= 180)
//      ang = sqrt(dyaw² + dpitch²) olduğu için arkada VE yukarıda duran
//      hedefte ang 180'i aşabiliyor; "180° FOV" ayarı tam da tarama
//      yapması gereken hedefleri eliyordu. 180'de koni kontrolü hiç
//      yapılmaz.
//
//  Koni kontrolü artık NOKTA BAŞINA: yakın mesafede kafa ile ayak
//  arasındaki açı farkı 40°'yi aşabilir, biri konide olmasa diğeri olabilir.
// =========================================================================
static bool pick_aim_target(uintptr_t hw, const float eye[3], const float cur_va[3],
                            int local_idx, int local_team, const AimParams& P,
                            float* out_pitch, float* out_yaw,
                            int* out_idx, int* out_hb, bool* out_bone)
{
    using namespace sdk::offsets::hw;
    auto* ents = *reinterpret_cast<uint8_t**>(hw + RVA_CL_ENTITIES_PTR);
    if (!ents) return false;

    const bool full_fov = (P.fov >= 180.f);

    // Bir entity'yi değerlendir: geçerli mi, skor (küçük = iyi), hedef açı,
    // seçilen hitbox.
    auto eval_entity = [&](int i, bool& valid, float& score,
                           float& tp, float& ty, int& hb, bool& bone_used) -> void {
        valid     = false;
        score     = 1e9f;
        hb        = -1;
        bone_used = false;
        if (i < 1 || i > 32 || i == local_idx) return;

        auto* ent = ents + (size_t)i * 3000;
        int mdl = *reinterpret_cast<int*>(ent + entity::curstate_modelindex);
        if (mdl == 0) return;
        int efx = *reinterpret_cast<int*>(ent + entity::curstate_effects);
        if (efx & entity::EF_NODRAW) return;
        // Ölü ya da son paketlerde yok (görüş alanımızdan çıkmış, eski kopya)
        if (sdk::player_dead(hw, i, ent) || sdk::player_lag(hw, ent) > 0.1f) return;

        // 1..32 yalnız oyunculara ayrılmıştır; adı olmayan slot boştur.
        const sdk::pinfo::Info& pi = sdk::pinfo::get(hw, i);
        if (!pi.valid || !sdk::pinfo::is_enemy(local_team, pi.team)) return;

        float* o = reinterpret_cast<float*>(ent + entity::origin);

        // Kullanıcı usehull: 1 = çömelik (origin.z 18 aşağı kayar, kafa
        // origin'e göre yine ~+20 kalır — sadece model pozu değişir).
        int hull = *reinterpret_cast<int*>(ent + entity::curstate_usehull);
        const bool crouched = (hull == 1);

        // GERÇEK HITBOX: oyuncu bu kare çizildiyse studio hitbox merkezleri
        // dünya koordinatında hazır (bkz. sdk/bonecache.h). Yoksa nullptr.
        const sdk::bones::Entry* be =
            P.use_bones ? sdk::bones::get(hw, i, BONE_MAX_AGE) : nullptr;

        // Denenecek hitbox sırası.
        int try_hb[4];
        int n_try;
        if (P.scan) {
            n_try = 4;
            try_hb[0] = 0; try_hb[1] = 1; try_hb[2] = 2; try_hb[3] = 3;
        } else {
            n_try = 1;
            try_hb[0] = (P.hitbox < 0 || P.hitbox > 3) ? 1 : P.hitbox;
        }

        for (int k = 0; k < n_try; ++k) {
            // Hedef nokta. (LEAD YOK — CS 1.6 hitscan + lag-comp; ileri
            // tahmin çifte telafi yapıp ıskalatıyor.)
            //   1. tercih: gerçek studio hitbox merkezi (bone matrisinden)
            //   2. tercih: origin + sabit hitbox Z (eski tahmin)
            float tx, typ, tz;
            bool  this_bone = false;
            if (be && (be->mask & (1u << try_hb[k]))) {
                const float bx = be->pt[try_hb[k]][0];
                const float by = be->pt[try_hb[k]][1];
                const float bz = be->pt[try_hb[k]][2];
                const float bdx = bx - o[0], bdy = by - o[1], bdz = bz - o[2];
                // Akil kontrolu: kemik noktasi oyuncunun kendi origin'ine
                // yakin olmali (yanlis model/oyuncu karsiligi ya da bayat
                // matris bosluga nisan almasin).
                if (bdx*bdx + bdy*bdy + bdz*bdz <= 120.f*120.f &&
                    fabsf(bdz) <= 85.f) {
                    tx  = bx;
                    typ = by;
                    tz  = bz;
                    this_bone = true;
                }
            }
            if (!this_bone) {
                float fb[3];
                sdk::hb_fallback::point(ent, o, try_hb[k], crouched, fb);
                tx  = fb[0];
                typ = fb[1];
                tz  = fb[2];
            }

            float dx = tx  - eye[0];
            float dy = typ - eye[1];
            float dist_xy2 = dx*dx + dy*dy;
            if (dist_xy2 < 1.f) return;
            float dz = tz - eye[2];
            float dist2 = dist_xy2 + dz * dz;
            if (dist2 > 8192.f*8192.f) return;

            float yaw   = atan2f(dy, dx) * R2D;
            float dxy   = sqrtf(dist_xy2);
            float pitch = -atan2f(dz, dxy) * R2D;

            float dy_ang = wrap180(yaw   - cur_va[1]);
            float dp_ang = wrap180(pitch - cur_va[0]);
            float ang    = sqrtf(dy_ang*dy_ang + dp_ang*dp_ang);

            if (!full_fov && ang > P.fov) continue;   // bu nokta koni dışı

            // Görünürlük: göz → AIM NOKTASI katı duvarla kesilmemeli
            if (P.wallcheck) {
                float s[3] = { eye[0], eye[1], eye[2] };
                float e[3] = { tx, typ, tz };
                if (!sdk::trace::visible(hw, s, e, i)) continue;  // kapalı → sıradaki hitbox
            }

            tp        = pitch;
            ty        = yaw;
            hb        = try_hb[k];
            bone_used = this_bone;
            score     = (P.priority == 1) ? sqrtf(dist2) : ang;

            // HEDEF SADAKATİ: kilitli düşmana skor avantajı. Aynı karede
            // iki düşman varsa her tick birbirine atlamak (kafa hoplama)
            // hem oynanışı bozar hem aimbot imzasıdır. Avantaj, başka
            // hedef belirgin şekilde daha iyiyse (ölü/duvar arkası hariç)
            // geçişi engeller.
            if (P.priority == 0 && P.prefer_bonus > 0.f && i == P.prefer_idx)
                score -= P.prefer_bonus;

            valid     = true;
            return;
        }
    };

    // --- HEDEF SEÇİMİ: en küçük skor kazanır ---
    float best_score = 1e9f;
    int   best_i     = -1;
    int   best_hb    = -1;
    bool  best_bone  = false;
    float best_p = 0.f, best_y = 0.f;

    for (int i = 1; i <= 32; ++i) {
        bool v, bu; float sc, tp, ty; int hb;
        eval_entity(i, v, sc, tp, ty, hb, bu);
        if (!v) continue;
        if (sc < best_score) {
            best_score = sc;
            best_i     = i;
            best_p     = tp;
            best_y     = ty;
            best_hb    = hb;
            best_bone  = bu;
        }
    }

    // STICKY TARGET: kilitli hedef hâlâ geçerli ve yeni adaydan belirgin
    // şekilde kötü değilse ona sadık kal (wobble önleme).
    //
    // SILENT ve RAGE'DE STICKY YOK (P.sticky=false): crosshair'e en yakın
    // aday her zaman kazanır. Eski 3° tolerans silent'ta mermiyi ESKİ
    // hedefe gönderiyordu → önündeki düşmanın içinden geçip hasar vermiyordu.
    //
    // NOT: bu blok skorun AÇI olduğunu varsayar; sticky yalnızca legit
    // profilde (priority = 0) açılır, rage'de kapalıdır.
    if (P.sticky &&
        g_locked_idx >= 1 && g_locked_idx <= 32 && g_locked_idx != best_i &&
        !(best_i >= 0 && best_score <= 1.f)) {
        bool v, bu; float sc, tp, ty; int hb;
        eval_entity(g_locked_idx, v, sc, tp, ty, hb, bu);
        if (v) {
            float best_eff = (best_i < 0) ? 1e9f : best_score;
            if ((full_fov || sc < P.fov) && (sc - best_eff) < 3.f) {
                *out_pitch = tp;
                *out_yaw   = ty;
                if (out_idx)  *out_idx  = g_locked_idx;
                if (out_hb)   *out_hb   = hb;
                if (out_bone) *out_bone = bu;
                g_lock_frames++;
                return true;
            }
        }
    }

    if (best_i < 0) {
        g_locked_idx  = -1;
        g_lock_frames = 0;
        return false;
    }

    *out_pitch = best_p;
    *out_yaw   = best_y;
    if (out_idx)  *out_idx  = best_i;
    if (out_hb)   *out_hb   = best_hb;
    if (out_bone) *out_bone = best_bone;
    g_locked_idx  = best_i;
    g_lock_frames = 1;
    return true;
}

// =========================================================================
//  Debug sayaçları — menüde göster
// =========================================================================
int  g_dbg_aim_last_idx   = -1;
int  g_dbg_aim_targets    = 0;
int  g_dbg_aim_hitbox     = -1;   // son seçilen hitbox (rage taraması teşhisi)
bool g_dbg_aim_bone       = false; // son aim noktası gerçek hitbox'tan mı geldi
// seed-senkron no-spread teshisi
uint32_t g_dbg_seed       = 0;
int      g_dbg_seed_byte  = -1;
float    g_dbg_seed_x     = 0.f;
float    g_dbg_seed_y     = 0.f;
int      g_dbg_seed_passed  = 0;
int      g_dbg_seed_blocked = 0;
int      g_dbg_seed_forced  = 0;   // max_hold dolduğu için kötü seed'le çıkan
int      g_dbg_seed_hold    = 0;
bool     g_dbg_seed_ok    = false;
float g_dbg_aim_last_pitch = 0.f;
float g_dbg_aim_last_yaw   = 0.f;
bool g_dbg_aim_fired       = false;

// =========================================================================
//  BHOP — zıplama tuşu basılıyken yere değilen tick'te zıpla.
//
//  Motor, önceki komutta da basılı olan IN_JUMP'ı saymaz. Tuşu her iki tick'te
//  bir bırakmak inişlerin yarısında bir tick sürtünme yediriyordu. Havada tuş
//  bırakılır, yere değince basılır.
//
//  Sunucunun da aynı komutta değdiği kesin değilse (sure = false) tek basış havada
//  boşa gidebilir; düzeltme gelene kadar yerde kalınır ve yerdeki her komut hızın
//  ~%12'sini siler. O zaman zıpladıktan sonra RETRY süresince bas-bırak sürer.
//
//  Havada düşey hız her komutta değişir. STALE süresince hiç değişmezse motor
//  tahmin yapmıyordur, yer bilgisi de eskidir; o zaman hep bas-bırak yapılır.
// =========================================================================
// Bu komut zıplatacaksa true döner.
static bool bhop(const sdk::localview::PMove& m, float frametime, bool sure, uint16_t* buttons) {
    constexpr float RETRY = 0.04f, STALE = 0.25f;
    static bool  s_prev  = false;    // önceki komutta zıplama gitti mi
    static bool  s_retry = false;    // son inişin yeri kesin değildi
    static float s_air   = 0.f;      // havada geçen süre
    static int   s_cmds  = 0;        // havada geçen komut
    static float s_vel_z = 0.f, s_still = 0.f;

    s_still = m.vel_z != s_vel_z ? 0.f : s_still + frametime;
    s_vel_z = m.vel_z;

    if (!(*buttons & IN_JUMP)) {
        s_prev = s_retry = false; s_air = 0.f; s_cmds = 0;
        return false;
    }

    const bool walking = m.ok && m.movetype == 3 && m.waterlevel < 2;
    bool press = !s_prev;

    if (walking && !m.on_ground) {
        s_air += frametime; ++s_cmds;
        const bool retry = s_retry && (s_air <= RETRY || s_cmds <= 3);
        if (!retry && s_still < STALE) press = false;
    } else {
        s_air = 0.f; s_cmds = 0; s_retry = !sure;
    }
    if (!press) *buttons &= ~IN_JUMP;
    s_prev = press;
    return press;
}

// Otomatik strafe. Nişan kodundan SONRA çalışır: itiş, sunucuya gerçekten giden
// açıya göre hesaplanır. Oyuncunun niyeti nişandan önceki bakış ve tuşlarındadır.
static void strafe(uintptr_t hw, float frametime, const sdk::localview::PMove& m,
                   bool held, bool jump, const features::autostrafe::Cmd& c)
{
    const sdk::localview::Motion v = sdk::localview::motion(hw);
    if (!m.ok || !v.ok) { features::autostrafe::reset(); return; }

    features::autostrafe::State st;
    uint32_t ip; uint16_t port;
    memcpy(&ip,   reinterpret_cast<const void*>(hw + sdk::offsets::hw::RVA_CLS_SERVER_IP),   sizeof(ip));
    memcpy(&port, reinterpret_cast<const void*>(hw + sdk::offsets::hw::RVA_CLS_SERVER_PORT), sizeof(port));
    st.server = static_cast<uint64_t>(ip) << 16 | port;
    for (int k = 0; k < 3; ++k) st.vel[k] = v.vel[k];
    st.maxspeed  = v.maxspeed;
    st.airaccel  = v.airaccel;
    st.friction  = v.friction;
    st.gravity   = v.gravity;
    st.punch_yaw = v.punch_yaw;
    st.ducked    = v.ducked;
    st.on_ground = m.on_ground;
    st.walking   = m.movetype == 3 && m.waterlevel < 2;

    features::autostrafe::tick(st, frametime, held, jump && m.on_ground,
                               cheats::g.bhop_strafe, c);
}

static bool s_bunny = false;     // bunny kodu çalışıyor

// Bunny kapandı ya da oyundan çıkıldı: hareketle ilgili her şey baştan.
static void bunny_off()
{
    if (!s_bunny) return;
    s_bunny = false;
    features::autostrafe::reset();
    hooks::prediction::reset();
}

// =========================================================================
//  Hook gövdesi
//
//  1. o_fn çağır (cmd normal şekilde doldurulur)
//  2. Punchangle SNAPSHOT
//  3. LegitBot (açıksa aimbot/rage yolu kapalı)
//  4. Aimbot: crosshair'e en yakın GÖRÜNÜR düşmanı bul
//  5. cmd->viewangles'a target - punchangle yaz (server + punch = tam target)
//  6. Auto-fire / triggerbot: IN_ATTACK
// =========================================================================
static void __cdecl hk_fn(float frametime, void* cmd, int active)
{
    using namespace cheats;
    using namespace sdk::offsets::hw;

    // hw.dll süreç boyunca yüklü — her tick loader kilidine girme.
    static uintptr_t s_hw = 0;
    if (!s_hw) s_hw = (uintptr_t)GetModuleHandleA("hw.dll");
    const uintptr_t hw = s_hw;

    // Orijinali her zaman çağır — cmd normal şekilde doldurulsun
    o_fn(frametime, cmd, active);

    if (!hw || !cmd) return;

    // Menüde, bağlanırken, harita değişirken dokunma (cls.state 5 = ca_active)
    if (!active || *reinterpret_cast<const int*>(hw + RVA_CLS_STATE) != 5) {
        features::legitbot::reset();
        features::bullet::forget_server();
        bunny_off();
        return;
    }

    // -------------------------------------------------------------------------
    //  PUNCHANGLE SNAPSHOT
    //  Server shot yönü = cmd->viewangles + server punchangle. Aim'den bu
    //  snapshot'ı çıkararak sprey sırasında bile hedefe isabet sağlarız.
    // -------------------------------------------------------------------------
    float* pa = reinterpret_cast<float*>(hw + RVA_CL_PUNCHANGLE);
    float snap_punch_p = pa[0];
    float snap_punch_y = pa[1];

    // "Geri tepme yok" burada DEĞİL, V_CalcRefdef kancasında uygulanır: yalnız
    // ekrana giden punch silinir. cl.punchangle'a dokunulsaydı nişan telafisi
    // bir sonraki karede 0 okur, sprey sırasında mermi sapardı.

    auto* cmdb    = reinterpret_cast<uint8_t*>(cmd);
    float*    va  = reinterpret_cast<float*>(cmdb + CMD_VIEWANGLES);
    float*    fwd = reinterpret_cast<float*>(cmdb + CMD_FORWARDMOVE);
    float*    sdm = reinterpret_cast<float*>(cmdb + CMD_SIDEMOVE);
    uint16_t* buttons = reinterpret_cast<uint16_t*>(cmdb + CMD_BUTTONS);

    // Bunny: zıplama nişandan önce, strafe en sonda (bu işlevin sonu).
    const sdk::localview::PMove pm = sdk::localview::pmove(hw);
    const bool jump_held = (*buttons & IN_JUMP) != 0;
    bool jump_now = false;
    features::autostrafe::Cmd move;
    if (g.bhop) {
        s_bunny = true;
        hooks::prediction::note();
        jump_now = bhop(pm, frametime, hooks::prediction::sure_landing(), buttons);
        move.view_yaw = va[1]; move.key_fwd = *fwd; move.key_side = *sdm;
    } else {
        bunny_off();
    }

    g_dbg_aim_fired = false;
    g_dbg_aim_last_idx = -1;
    g_dbg_aim_hitbox   = -1;
    g_dbg_aim_bone     = false;

    // -------------------------------------------------------------------------
    //  LEGITBOT  -  ayri kod yolu (ZeMon LegitBot mantigi).
    //  Acikken mevcut aimbot/rage devre disi kalir; kendi hedef secimi,
    //  PSilent yumusatmasi, AC bypass'i, recoil/autoshoot/tapping'i vardir.
    // -------------------------------------------------------------------------
    if (g.legitbot) {
        // Mevcut aim angajman state'ini birak.
        s_aim_engaged  = false;
        s_aim_target   = -1;
        s_pending_fire = 0;

        features::legitbot::Cmd lcmd;
        lcmd.viewangles  = va;
        lcmd.forwardmove = fwd;
        lcmd.sidemove    = sdm;
        lcmd.buttons     = buttons;
        features::legitbot::tick(hw, lcmd, snap_punch_p, snap_punch_y);
    } else {
        features::legitbot::reset();
    }

    // -------------------------------------------------------------------------
    //  AIMBOT
    // -------------------------------------------------------------------------
    // RAGE, aimbot toggle'ından BAĞIMSIZ olarak aim yolunu açar ve
    // parametreleri ezer (aşağıdaki profil kurulumu).
    const bool aim_on = (g.aimbot || g.rage) && !g.legitbot;
    bool aim_has_target = false;
    if (aim_on) {
        auto* ents = *reinterpret_cast<uint8_t**>(hw + RVA_CL_ENTITIES_PTR);
        if (ents) {
            int local_num  = *reinterpret_cast<int*>(hw + RVA_CL_PLAYERNUM);
            int local_idx  = local_num + 1;
            auto* lbase    = ents + (size_t)local_idx * 3000;
            float* lo      = reinterpret_cast<float*>(lbase + entity::origin);
            // Göz yüksekliği = origin + pmove->view_ofs.z.
            // CS 1.6 gerçek değerleri (canlı pmove ölçümü): ayakta 17,
            // çömelmede 12. 28 HL tek-oyunculu VEC_VIEW değeridir; CS 1.6'da
            // nişanı her mesafede 11 unit aşağı (gövdeye) kaydırıyordu.
            int   local_hull = *reinterpret_cast<int*>(lbase + entity::curstate_usehull);
            float eye_z      = sdk::localview::eye_height(
                                   hw, (*buttons & IN_DUCK) || local_hull == 1);
            float eye[3]     = { lo[0], lo[1], lo[2] + eye_z };
            int local_team = team_from_pinfo(hw, local_idx);

            // MERDİVEN KORUMASI: merdivende (MOVETYPE_FLY=5) GoldSrc baktığın
            // yöne tırmandırır. Silent aim pitch/yaw'ı enemy'ye çevirince
            // tırmanış bozulur, seni geri atar. Merdivendeyken aim'i uygulama.
            int  local_mvt  = *reinterpret_cast<int*>(lbase + entity::curstate_movetype);
            bool on_ladder  = (local_mvt == 5);

            float tp = 0.f, ty = 0.f;
            int   tidx = -1;
            int   thb  = -1;
            bool  tbone = false;

            // ---------------- AIM PROFİLİ ----------------
            //  RAGE açıksa rage ayarları, değilse legit aimbot ayarları.
            //  Legit dalı ESKİ DAVRANIŞI BİREBİR korur (sticky = !silent,
            //  tarama kapalı, priority = açı).
            AimParams P;
            bool  prof_silent;
            float prof_smooth;
            bool  prof_auto_fire;
            if (g.rage) {
                P.fov       = (g.rage_fov < 1.f) ? 1.f : g.rage_fov;
                P.hitbox    = g.rage_hitbox;
                P.wallcheck = g.rage_wallcheck;
                P.scan      = g.rage_hitbox_scan;
                P.priority  = g.rage_priority;
                P.sticky    = false;            // her tick en iyi adaya geç
                P.use_bones = g.rage_bone_aim;
                prof_silent    = g.rage_silent;
                prof_smooth    = 0.f;           // rage = her zaman anlık snap
                prof_auto_fire = g.rage_auto_fire;
            } else {
                P.fov       = g.aimbot_fov;
                P.hitbox    = g.aimbot_hitbox;
                P.wallcheck = g.aim_wallcheck;
                P.scan      = false;
                P.priority  = 0;
                P.sticky    = !g.aimbot_silent;
                P.use_bones = true;             // gercek studio hitbox (taze kemik varsa)
                prof_silent    = g.aimbot_silent;
                prof_smooth    = (g.aimbot_smooth < 0.f) ? 0.f :
                                 (g.aimbot_smooth > 20.f ? 20.f : g.aimbot_smooth);
                prof_auto_fire = g.aim_auto_fire;
            }

            // SILENT / RAGE hedef sadakati: kilitli düşmana 4.5° skor
            // avantajı. Aksi halde iki düşman arasında her tick en yakın
            // olan kazanır → kafa hoplama (klasik aimbot imzası).
            // Legit non-silent zaten P.sticky ile korunuyor.
            if (prof_silent && s_aim_engaged && s_aim_target > 0) {
                P.prefer_idx   = s_aim_target;
                P.prefer_bonus = 4.5f;
            }

            if (pick_aim_target(hw, eye, va, local_idx, local_team, P,
                                &tp, &ty, &tidx, &thb, &tbone))
            {
                aim_has_target = true;
                g_dbg_aim_targets++;
                g_dbg_aim_last_idx   = tidx;
                g_dbg_aim_hitbox     = thb;
                g_dbg_aim_bone       = tbone;
                if (P.use_bones) {
                    if (tbone) sdk::bones::g_bone_hits++;
                    else       sdk::bones::g_bone_miss++;
                }
                g_dbg_aim_last_pitch = tp;
                g_dbg_aim_last_yaw   = ty;

                // =========================================================
                //  İNSAN GİBİ NİŞAN — snap yok, snap-back yok.
                //
                //  Sunucu her komutta cmd->viewangles'ı görür. Hedefe tek
                //  tick'te atlamak ve sonraki tick geri dönmek en net
                //  silent-aim imzasıdır. Burada açı tick başına en fazla
                //  aim_max_step kadar taşınır ve hedefte KALIR.
                // =========================================================
                const bool silent = prof_silent;

                // Angajman başlangıcı: mevcut kullanıcı açısından başla.
                if (!s_aim_engaged) {
                    s_sent_pitch  = va[0];
                    s_sent_yaw    = va[1];
                    s_aim_engaged = true;
                    s_aim_silent  = silent;
                    s_aim_target  = -1;
                    s_aim_hold    = 0;
                    s_lost_ticks  = 0;
                    if (!s_have_last_cmd) {
                        s_last_cmd_pitch = va[0];
                        s_last_cmd_yaw   = va[1];
                        s_have_last_cmd  = true;
                    }
                }

                // Hedef değişti mi? İnsan tepki süresi kadar bekle.
                //  İlk hedef : 3-8 tick (30-80 ms)
                //  Hedef değişimi, silent : 6-14 tick (60-140 ms)
                //  Hedef değişimi, görsel : 2-5 tick (kamera kilitlenmesin)
                // Bu sürede ateş basılmaz.
                if (tidx != s_aim_target) {
                    float d0p = wrap180(tp - s_sent_pitch);
                    float d0y = wrap180(ty - s_sent_yaw);
                    float d0  = sqrtf(d0p*d0p + d0y*d0y);

                    if (s_aim_target < 0)
                        s_aim_hold = (d0 < 4.f) ? 0 : (int)rnd_f(3.f, 8.f);
                    else
                        s_aim_hold = silent ? (int)rnd_f(6.f, 14.f)
                                            : (int)rnd_f(2.f, 5.f);

                    s_aim_target = tidx;
                }
                if (s_aim_hold > 0) --s_aim_hold;

                // Yumuşak yaklaşma. Oransal: uzaktayken max_step, hedefe
                // yaklaşınca yavaşlar. Böylece ne ışınlanma ne de robotik
                // sabit hız olur.
                float dp_t = wrap180(tp - s_sent_pitch);
                float dy_t = wrap180(ty - s_sent_yaw);
                float dist = sqrtf(dp_t*dp_t + dy_t*dy_t);

                float max_step = g.aim_max_step;
                if (max_step < 0.5f) max_step = 0.5f;
                if (max_step > 20.f) max_step = 20.f;
                // Legit profildeki "yumuşatma" slidersesi de hızı kısar.
                if (!silent && prof_smooth > 0.f)
                    max_step /= (1.f + prof_smooth * 0.35f);
                // Sabit açısal hız (her tick tam 6°) robotik bir imzadır.
                // İnsan fare hareketi tick'ten tick'e değişir: ±%15.
                max_step *= rnd_f(0.85f, 1.15f);

                const float tol = (g.aim_fire_tol < 0.05f) ? 0.05f : g.aim_fire_tol;
                const bool aligned = (dist <= tol);

                // MİKRO DURAKLAMA: insan takibi her tick pürüzsüz değildir.
                // Küçük bir ihtimalle 1 tick hiç ilerlemez (sakkad/düzeltme).
                bool micro_pause = false;
                if (g.aim_micro_pause > 0.f && !aligned &&
                    rnd_f(0.f, 100.f) < g.aim_micro_pause)
                    micro_pause = true;

                if (s_aim_hold == 0 && dist > 0.0001f && !micro_pause) {
                    if (aligned) {
                        s_sent_pitch = tp;
                        s_sent_yaw   = ty;
                    } else {
                        float step = dist * 0.55f;
                        if (step > max_step) step = max_step;
                        const float k = step / dist;
                        s_sent_pitch = wrap180(s_sent_pitch + dp_t * k);
                        s_sent_yaw   = wrap180(s_sent_yaw   + dy_t * k);
                    }
                }

                // Küçük insan titremesi: her tick aynı piksele kilitlenmesin.
                float jp = 0.f, jy = 0.f;
                if (g.aim_jitter > 0.f) {
                    jp = rnd_f(-g.aim_jitter, g.aim_jitter);
                    jy = rnd_f(-g.aim_jitter, g.aim_jitter);
                }

                if (on_ladder) {
                    // Merdivende açı yazmıyoruz; angajmanı da bırak ki
                    // inince eski hedef açısından devam etmesin.
                    s_aim_engaged  = false;
                    s_aim_target   = -1;
                    s_pending_fire = 0;
                } else {
                    const float old_yaw = va[1];

                    // Geri tepme telafisi oranı. 1.0 = tam telafi (mermi
                    // hedefte), düşük değer = bir miktar recoil kalır
                    // (insan görünümü). Varsayılan 0.98: 10° punch'ta
                    // sadece 0.2° sapma, uzun spreyde bile ıskalatmaz.
                    float pc = g.aim_punch_comp;
                    if (pc < 0.f) pc = 0.f;
                    if (pc > 1.f) pc = 1.f;

                    // Punch telafisi HER tick: atış tick'inde punch kadar
                    // ani sıçrama olmaz, sunucu düzgün recoil kontrolü görür.
                    va[0] = s_sent_pitch + jp - snap_punch_p * pc;
                    va[1] = s_sent_yaw   + jy - snap_punch_y * pc;

                    if (va[0] >  89.f) va[0] =  89.f;
                    if (va[0] < -89.f) va[0] = -89.f;
                    va[1] = wrap180(va[1]);

                    // SERT SINIR: jitter + punch + adım toplamı 8°'yi
                    // geçmesin (ReAimDetector SENS eşiği).
                    cap_cmd_delta(&va[0], &va[1], g.aim_hard_cap);
                    if (va[0] >  89.f) va[0] =  89.f;
                    if (va[0] < -89.f) va[0] = -89.f;
                    va[1] = wrap180(va[1]);

                    rotate_movement(old_yaw, va[1], fwd, sdm);

                    // Non-silent: görsel kamera da yumuşak takip etsin.
                    if (!silent) {
                        float* cva = reinterpret_cast<float*>(hw + RVA_CL_VIEWANGLES);
                        cva[0] = s_sent_pitch + jp;
                        cva[1] = s_sent_yaw   + jy;
                        if (cva[0] >  89.f) cva[0] =  89.f;
                        if (cva[0] < -89.f) cva[0] = -89.f;
                        cva[1] = wrap180(cva[1]);
                    }
                }

                // =========================================================
                //  ATEŞ KARARI — sadece açı hedefe oturduğunda.
                // =========================================================
                // Kullanıcı bu tick'te ateş ediyor mu? (o_fn input'tan doldurdu)
                bool user_fire = (*buttons & IN_ATTACK) != 0;

                // TRIGGERBOT: GÖRSEL crosshair hedefe çok yakınken ateş et.
                bool trig = false;
                if (g.triggerbot) {
                    float* cva = reinterpret_cast<float*>(hw + RVA_CL_VIEWANGLES);
                    float dpa = fabsf(wrap180(tp - cva[0]));
                    float dya = fabsf(wrap180(ty - cva[1]));
                    trig = (dpa + dya < 2.0f);
                }

                // Silent aim: kullanıcı ateşlediği anda açı henüz hedefte
                // değilse mermiyi hemen çıkarma. Birkaç tick içinde hizalanınca
                // çıkar → "ateş tick'inde 60° dönüş" imzası oluşmaz.
                if (silent && user_fire && !aligned && s_aim_hold == 0) {
                    if (s_pending_fire <= 0) s_pending_fire = 8;
                }
                if (s_pending_fire > 0) {
                    if (aligned && s_aim_hold == 0) {
                        *buttons |= IN_ATTACK;
                        s_pending_fire = 0;
                    } else {
                        *buttons &= ~IN_ATTACK;
                        --s_pending_fire;
                    }
                }

                // Auto-fire / triggerbot sadece hizalandığında basar.
                if ((prof_auto_fire || trig) && !on_ladder &&
                    aligned && s_aim_hold == 0) {
                    *buttons |= IN_ATTACK;
                }

                // Gerçekten ateş ediliyor mu? (auto-stop ve debug için)
                bool firing = (*buttons & IN_ATTACK) != 0;
                g_dbg_aim_fired = firing;

                // =========================================================
                //  AUTO-STOP (rage)
                //  CS 1.6'da silahın isabet katsayısı oyuncu HIZINA bağlıdır
                //  (CBasePlayer::m_flAccuracy). Ateş edilen tick'te hareket
                //  girdisini keserek saçılmayı daraltırız.
                //  MOVEMENT-FIX'TEN SONRA uygulanır: o blok fwd/sdm'yi yaw
                //  değişimine göre döndürüyor, önce sıfırlasak geri büyütürdü.
                // =========================================================
                if (g.rage && g.rage_auto_stop && firing && !on_ladder) {
                    *fwd = 0.f;
                    *sdm = 0.f;
                }
            } else {
                // Hedef yok: açıyı hemen bırakma; aşağıdaki blok yumuşakça
                // kullanıcının görüşüne döndürür.
                s_aim_target   = -1;
                s_pending_fire = 0;
            }
        }
    }

    // =========================================================================
    //  HEDEF YOK / AIM KAPALI — sessiz açıyı yumuşakça kullanıcının görüşüne
    //  geri getir. Ani "snap-back" yok.
    //
    //  Hedef bir tick'te kayboldu diye hemen dönmüyoruz: 3 tick grace
    //  (duvar kontrolü / PVS anlık düşmesi) sonra dönüş başlar.
    // =========================================================================
    if (!aim_has_target && s_aim_engaged) {
        if (++s_lost_ticks > 2) {
            if (s_aim_silent) {
                float dp = wrap180(va[0] - s_sent_pitch);
                float dy = wrap180(va[1] - s_sent_yaw);
                float dist = sqrtf(dp*dp + dy*dy);

                if (dist < 0.15f) {
                    s_aim_engaged  = false;
                    s_aim_target   = -1;
                    s_pending_fire = 0;
                    s_lost_ticks   = 0;
                } else {
                    float max_step = g.aim_max_step;
                    if (max_step < 0.5f) max_step = 0.5f;
                    if (max_step > 20.f) max_step = 20.f;
                    max_step *= rnd_f(0.85f, 1.15f);

                    float step = dist * 0.45f;
                    if (step > max_step) step = max_step;
                    const float k = step / dist;

                    s_sent_pitch = wrap180(s_sent_pitch + dp * k);
                    s_sent_yaw   = wrap180(s_sent_yaw   + dy * k);

                    float pc = g.aim_punch_comp;
                    if (pc < 0.f) pc = 0.f;
                    if (pc > 1.f) pc = 1.f;

                    const float old_yaw = va[1];
                    va[0] = s_sent_pitch - snap_punch_p * pc;
                    va[1] = s_sent_yaw   - snap_punch_y * pc;
                    if (va[0] >  89.f) va[0] =  89.f;
                    if (va[0] < -89.f) va[0] = -89.f;
                    va[1] = wrap180(va[1]);

                    cap_cmd_delta(&va[0], &va[1], g.aim_hard_cap);
                    if (va[0] >  89.f) va[0] =  89.f;
                    if (va[0] < -89.f) va[0] = -89.f;
                    va[1] = wrap180(va[1]);

                    rotate_movement(old_yaw, va[1], fwd, sdm);
                }
            } else {
                // Non-silent: kamera zaten hedefte kaldı; state'i bırak.
                s_aim_engaged  = false;
                s_aim_target   = -1;
                s_pending_fire = 0;
                s_lost_ticks   = 0;
            }
        }
    } else {
        s_lost_ticks = 0;
    }

    // Angajman yokken sunucuya giden açı kullanıcının kendi açısıdır.
    // Sert sınırın referansını güncel tut: yeni angajman başlarken eski
    // bir açıdan yanlış delta hesaplanmasın.
    if (!s_aim_engaged) {
        s_last_cmd_pitch = va[0];
        s_last_cmd_yaw   = va[1];
        s_have_last_cmd  = true;
    }

    // =========================================================================
    //  SEED-SENKRON NO-SPREAD
    //
    //  Bu blok EN SONDA, aimbot/triggerbot IN_ATTACK'i set ettikten SONRA
    //  calisir: ates edilecek tick'in seed'ini hesaplar, sacilma esigin
    //  uzerindeyse IN_ATTACK'i geri alir -> mermi cikmaz, iyi seed beklenir.
    //
    //  seed = komut sequence (CL_PredictMove'da kanitlandi). Sayac 1'er
    //  arttigi icin iyi seed'ler duzenli araliklarla gelir.
    // =========================================================================
    // NOT: bu sayaçlar FONKSİYON statikleri — ateş kesilince sıfırlanmaları
    // gerekir, yoksa önceki spray'in beklemesi yeni spray'in ilk atışını
    // zorla kötü seed'le çıkarır.
    static int s_hold         = 0;
    static int s_hold_limit   = 0;   // bu bekleme için rastgele tavan
    static int s_clean_streak = 0;
    static int s_ns_idle      = 0;

    if (g.nospread_seed && (*buttons & IN_ATTACK)) {
        s_ns_idle = 0;
        int seq = *reinterpret_cast<int*>(hw + RVA_CL_SEQ_OUTGOING);
        uint32_t seed = static_cast<uint32_t>(seq + g.nospread_seq_off);

        float sx = 0.f, sy = 0.f;
        sdk::shared_random::spread_for_seed(seed, sx, sy);
        float worst = (fabsf(sx) > fabsf(sy)) ? fabsf(sx) : fabsf(sy);

        g_dbg_seed       = seed;
        g_dbg_seed_byte  = static_cast<int>(seed & 0xFFu);
        g_dbg_seed_x     = sx;
        g_dbg_seed_y     = sy;

        // Eşiği her atışta %15 oynat: sabit bir kesme çizgisi kalmasın,
        // seed seçimi deterministik bir desen gibi görünmesin.
        const float thresh = g.nospread_thresh * rnd_f(0.85f, 1.15f);

        // MAX HOLD: üst üste bu kadar komut tutulduysa saçılma kötü olsa
        // bile ateş et → en kötü gecikme sınırlı kalır, sprey kilitlenmez.
        //
        //   max_hold <= 0  →  SINIRSIZ: asla zorla kötü seed'le ateş etme.
        //
        // ESKİ HATA: koşul `s_hold < max_hold` idi. max_hold = 0 iken
        // `0 < 0` false olduğu için else dalına düşüp HER ZAMAN ateş
        // ediyordu — "hiç zorlama" sanılan ayar filtreyi tamamen kapatıyordu.
        constexpr int MAX_CLEAN_STREAK = 8;

        // Bekleme tavanını her bekleme başında ±1 oynat: sabit "8 komut"
        // deseni oluşmasın (ateş aralığı düzenine bakan pluginler var).
        if (s_hold == 0) {
            int mh = g.nospread_max_hold;
            if (mh > 0) {
                mh += (int)rnd_f(-1.4f, 1.4f);
                if (mh < 1) mh = 1;
            }
            s_hold_limit = mh;
        }

        const bool bad_seed = (worst > thresh);
        const bool forced   = (s_hold_limit > 0 && s_hold >= s_hold_limit);

        // İNSAN PAYI: temiz seri uzadıkça kötü seed kabul etme ihtimali
        // artar. %30 taban + her temiz atışta +%4 (tavan %85). Böylece
        // 4-5 temiz atıştan sonra kötü seed fırsatları neredeyse hep
        // değerlendirilir; uzun "perfect" seri matematiksel olarak zorlaşır.
        float skip_pct = (float)g.nospread_skip + (float)s_clean_streak * 4.0f;
        if (skip_pct > 85.f) skip_pct = 85.f;
        const bool skip_filter = rnd_f(0.f, 100.f) < skip_pct;

        // RİTİM KIRICI: iyi seed gelse bile %2.5 ihtimalle bu komut
        // ateşlenmez. İnsan tetik disiplini; tam düzenli atış dizisini bozar.
        const bool rhythm_break = (rnd_f(0.f, 100.f) < 2.5f);

        // Üst üste MAX_CLEAN_STREAK temiz atıştan sonra bir sonraki atışı
        // zorla GENİŞ seed'e kaydır. "worst >= 0.55" eşiği, istatistikte
        // gerçekten kötü görünecek bir sapma garantiler.
        const bool want_dirty = (s_clean_streak >= MAX_CLEAN_STREAK);
        const bool dirty_ready = (worst >= 0.55f);

        bool fire_now;
        if (forced)
            fire_now = true;              // gecikme sınırı → kötü de olsa ateş
        else if (want_dirty)
            fire_now = dirty_ready;       // seriyi bozacak geniş seed bekle
        else
            fire_now = (!bad_seed || skip_filter) && !rhythm_break;

        if (!fire_now) {
            *buttons &= ~IN_ATTACK;       // kötü seed: bu tick ateş etme
            ++s_hold;
            g_dbg_seed_blocked++;
            g_dbg_seed_ok = false;
        } else {
            s_hold = 0;                   // ateş geçti, sayacı sıfırla
            if (bad_seed) {
                s_clean_streak = 0;       // seriyi bilerek bozduk
                g_dbg_seed_forced++;
                g_dbg_seed_ok = false;
            } else {
                ++s_clean_streak;
                g_dbg_seed_passed++;
                g_dbg_seed_ok = true;
            }
        }
        g_dbg_seed_hold = s_hold;
    } else if (g.nospread_seed) {
        // Ateş kesildi: biriken bekleme ve temiz seri yeni spray'e
        // taşınmasın (20 tick ≈ 200 ms sonra sıfırla).
        if (++s_ns_idle > 20) {
            s_hold         = 0;
            s_clean_streak = 0;
            s_ns_idle      = 0;
        }
    }

    if (g.bhop) {
        move.yaw = va[1]; move.forward = fwd; move.side = sdm;
        strafe(hw, frametime, pm, jump_held, jump_now, move);
        hooks::prediction::keep_speed(features::autostrafe::server_keeps_speed());
    }
}

// =========================================================================
//  Install / Remove  —  cldll_func_t slot overwrite
// =========================================================================
bool install() {
    uintptr_t hw = (uintptr_t)GetModuleHandleA("hw.dll");
    if (!hw) { core::log::err("createmove::install: hw.dll yok"); return false; }

    g_slot = reinterpret_cast<void**>(hw + sdk::offsets::hw::RVA_CB_CL_CREATEMOVE);

    // Double-inject koruması: slot zaten bizim hk_fn'i gösteriyorsa skip
    if (*g_slot == (void*)hk_fn) {
        core::log::info("CL_CreateMove: already hooked, skip");
        return true;
    }

    o_fn = reinterpret_cast<Fn>(*g_slot);
    if (!o_fn) { core::log::err("createmove::install: slot bos"); return false; }

    DWORD old;
    if (!VirtualProtect(g_slot, sizeof(void*), PAGE_READWRITE, &old)) {
        core::log::err("createmove::install: VirtualProtect fail");
        return false;
    }
    *g_slot = hk_fn;
    VirtualProtect(g_slot, sizeof(void*), old, &old);

    core::log::info("CL_CreateMove hooked (slot=%p orig=%p)", g_slot, o_fn);
    return true;
}

void remove() {
    if (g_slot && o_fn) {
        DWORD old;
        VirtualProtect(g_slot, sizeof(void*), PAGE_READWRITE, &old);
        *g_slot = o_fn;
        VirtualProtect(g_slot, sizeof(void*), old, &old);
    }
}

} // namespace hooks::createmove
