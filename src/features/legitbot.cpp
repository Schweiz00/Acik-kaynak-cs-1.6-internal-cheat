// =========================================================================
//  LegitBot
//
//  Bir tick'in akışı:
//    1. Yerel oyuncu nişan alabilecek durumda mı (hayatta, merdivende değil)
//    2. Kullanıcı fareyi oynattıysa kilidi bırak
//    3. Hedef seç: oyuncu -> bölge (önce kafa) -> nokta
//    4. Kritik sönümlü yayla nişanı hedefe taşı
//    5. Açıyı yaz (tek yer: write_aim), sonra ateş kararı
//
//  s.sent nişanın yönüdür. CS 1.6'da mermi yönü komut açısı + sunucu punchangle
//  + silahın saçılmasıdır; komuta s.sent - punch yazılır. Mermi çıkacak komutun
//  açısı ayrıca saçılmanın tersine eğilir (features/bullet) ve bölgenin
//  sunucudaki yerine göre hesaplanır (sdk/hitpoint).
//    PSilent    : yalnız komut değişir, ekran kullanıcıda kalır.
//    Görünür mod: cl.viewangles da yazılır, kamera s.sent'e sabitlenir; yalnız
//                 mermi komutu ekrandan ayrılır. Nişangâh bölgenin üstündeyse
//                 mermi bölgeye, değilse nişangâhın gösterdiği yere gider.
//
//  Görünür modda cl.viewangles, ekranda görünenin telafi kadar altındadır
//  (AK-47 spreyinde 5 derece). Kilit bitince bu pay punch'ın söndüğü hızla
//  geri verilir (Carry); verilmezse ekran bir anda o kadar aşağı düşer.
//
//  Yay her zaman çalışır; "yaklaşınca birebir otur" dalı yoktur. O dal kemik
//  titremesini ve bölge değişimini (kafa <-> göğüs) tek karede ekrana
//  yansıtıyordu. Sıkı kilidi yakın mesafedeki yüksek yay frekansı ile hedefin
//  açısal hızının ileri beslenmesi sağlar.
// =========================================================================
#include "legitbot.h"
#include "bullet.h"
#include "cheats.h"
#include "../sdk/offsets.h"
#include "../sdk/playerinfo.h"
#include "../sdk/bonecache.h"
#include "../sdk/entity_life.h"
#include "../sdk/hitbox_fallback.h"
#include "../sdk/hitpoint.h"
#include "../sdk/localview.h"
#include "../sdk/trace.h"

#include <windows.h>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace features::legitbot {

// ------------------------------------------------------------------ sabitler
static constexpr uint16_t IN_ATTACK  = 1u << 0;
static constexpr uint16_t IN_DUCK    = 1u << 2;
static constexpr uint16_t IN_ATTACK2 = 1u << 11;

static constexpr int    MOVETYPE_WALK = 3;
static constexpr int    MAX_PLAYERS   = 32;
static constexpr size_t ENT_STRIDE    = 3000;

static constexpr float PI_F = 3.14159265358979f;
static constexpr float D2R  = PI_F / 180.f;
static constexpr float R2D  = 180.f / PI_F;

enum Hitbox { HB_HEAD = 0, HB_CHEST, HB_STOMACH, HB_LEGS, HB_COUNT };

// Bölgenin yarıçapı (birim). Multipoint en çok bu kadar uzağa bakar; nişangâh bu
// kadar yakınsa bölgenin üstündedir.
static constexpr float HBOX_HALF[HB_COUNT] = { 4.5f, 7.0f, 6.5f, 5.5f };

static constexpr float MAX_RANGE       = 8192.f;
static constexpr float BONE_MAX_AGE_S  = 0.12f;
static constexpr float MSG_MAX_AGE_S   = 2.5f;   // ağ güncellemesi bundan eskiyse bayat
static constexpr float AWAY_MAX_S      = 0.1f;   // bu kadar süredir pakette olmayan oyuncu orada değildir
static constexpr float ORIGIN_DIFF_MAX = 96.f;   // çizim - ağ konumu farkı (ışınlanma)

// İleri tahmin sınırları
static constexpr float LEAD_MAX_UNITS   = 24.f;
static constexpr float LEAD_MAX_SPEED_H = 350.f;
static constexpr float LEAD_MAX_SPEED   = 450.f;

// Yay: smooth 1..30 -> doğal frekans (1/s). smooth 6 ≈ 19,7 1/s.
static constexpr float SPRING_NUM     = 128.f;
static constexpr float SPRING_DEN     = 0.5f;
static constexpr float SPRING_NEAR    = 1.2f;    // bu açının altında frekans artar
static constexpr float LOCK_OMEGA     = 60.f;    // oturmuş kilitte en düşük frekans
static constexpr float MAX_AIM_SPEED  = 720.f;   // derece/sn
static constexpr float MAX_TGT_SPEED  = 240.f;   // üstü sıçrama sayılır, ölçüme katılmaz
static constexpr float MAX_OWN_DEG    = 45.f;    // bir komutta kendi hareketimizden; üstü ışınlanma
static constexpr float TGT_VEL_TAU_S  = 0.045f;
static constexpr float COMP_TAU_S     = 0.060f;  // telafi oranı geçiş süresi
static constexpr float CARRY_MAX_S    = 1.0f;    // kilitten kalan pay en geç bu sürede biter
static constexpr float SETTLE_DEG     = 0.20f;   // kilit "oturdu" sayılır
static constexpr float HARD_CAP_DEG   = 7.0f;

// Fareyle kilidi bırakma. Yalnız kilit oturduktan sonra dinlenir; yoksa nişan
// alırken yapılan normal fare hareketi kilitlenmeyi hep bozardı.
// PSilent'te hiç dinlenmez: ekran kullanıcıda olduğu için fare sürekli oynar.
//
// Kilitliyken el boş durmaz: hedefi izler, tepmeyi aşağı çeker. Bu yüzden
// alınan yola değil, elin son MOUSE_TAU_S içindeki net kaymasına bakılır ve
// sınır hedefin hızıyla, punch'la birlikte büyür.
static constexpr float MOUSE_NOISE_DEG   = 0.02f;
static constexpr float MOUSE_RELEASE_DEG = 1.20f;
static constexpr float MOUSE_TAU_S       = 0.20f;
static constexpr float MOUSE_PACE_GAIN   = 1.30f;   // hedefi izleme payı
static constexpr float MOUSE_PUNCH_GAIN  = 0.50f;   // tepmeyi çekme payı
static constexpr float MOUSE_ALLOW_TAU_S = 1.00f;   // el, hedeften ve tepmeden geç durur
static constexpr float MOUSE_EXTEND_DEG  = 0.12f;
static constexpr DWORD MOUSE_WINDOW_MS   = 150;
static constexpr DWORD MOUSE_HOLD_MS     = 220;
static constexpr DWORD LOCK_SETTLE_MS    = 150;

static constexpr DWORD LOST_GRACE_MS = 90;       // kısa görünürlük kaybında bekleme
static constexpr DWORD TAP_WAIT_MS   = 500;
static constexpr DWORD HOLD_MS        = 150;     // kafaya gitmeyecek mermi en çok bu kadar bekler
static constexpr DWORD SPREAD_BOTH_MS = 40;      // sunucunun iki türüne de uyan komut aranır

// Mermi noktadan en çok bu kadar sapabilir (birim). Nokta kafa kutusunun
// merkezinden ~2 yukarıdadır; kutunun yarısı 2,5 yana, 4,2 yukarıdır. Kalanı
// hesaba girmeyen hatalara pay.
static constexpr float MISS = 1.5f;

// Autoscope: sağ tık darbesi, sonucu bekleme, atış sonrası kendi zoom dönüşü
static constexpr DWORD SCOPE_PULSE_MS  = 50;
static constexpr DWORD SCOPE_WAIT_MS   = 500;
static constexpr DWORD SCOPE_RESUME_MS = 2000;
static constexpr int   SCOPE_TRIES     = 2;

// ------------------------------------------------------------------ teşhis
int   g_dbg_target     = -1;
int   g_dbg_hitbox     = -1;
float g_dbg_aim_pitch  = 0.f;
float g_dbg_aim_yaw    = 0.f;
bool  g_dbg_psilent    = false;
bool  g_dbg_ac_blocked = false;
int   g_dbg_shots      = 0;
int   g_dbg_ent_scan   = 0;
int   g_dbg_ent_model  = 0;
int   g_dbg_ent_alive  = 0;
int   g_dbg_ent_team   = 0;
int   g_dbg_ent_fov    = 0;
int   g_dbg_ent_vis    = 0;
float g_dbg_dt         = 0.f;
float g_dbg_factor     = 0.f;

// ------------------------------------------------------------------ matematik
struct Ang { float p = 0.f, y = 0.f; };

static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static bool finite_f(float v) {
    return v > -1.0e6f && v < 1.0e6f;      // NaN karşılaştırmaları false döner
}

static bool finite3(const float* v) {
    return finite_f(v[0]) && finite_f(v[1]) && finite_f(v[2]);
}

static float wrap180(float a) {
    if (!(a >= -100000.f && a <= 100000.f)) return 0.f;
    while (a >  180.f) a -= 360.f;
    while (a < -180.f) a += 360.f;
    return a;
}

static float len2d(float x, float y) { return sqrtf(x * x + y * y); }

static float dist2(const float* a, const float* b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}

static Ang  sub(Ang a, Ang b)  { return { wrap180(a.p - b.p), wrap180(a.y - b.y) }; }
static float mag(Ang a)        { return len2d(a.p, a.y); }
static Ang  norm(Ang a)        { return { clampf(a.p, -89.f, 89.f), wrap180(a.y) }; }

// GetTickCount 49 günde başa döner; karşılaştırma farkın işaretiyle yapılır.
static bool before(DWORD now, DWORD t) { return static_cast<LONG>(now - t) < 0; }

// ------------------------------------------------------------------ durum
enum class Phase {
    Idle,      // açıya dokunulmuyor
    React,     // hedef seçildi, tepki süresi bekleniyor
    Track,     // hedefe gidiliyor / hedefte
    Return,    // PSilent: hedef bitti, kullanıcının açısına dönülüyor
};

// Bir nişan noktasının kimliği. Değişirse hedef hareket etmemiştir, biz başka
// yere bakıyoruzdur; iki örnekten hız çıkarılmaz.
struct PointKey {
    int  idx  = -1, hb = -1, pt = -1;
    bool bone = false;
    bool operator==(const PointKey& o) const {
        return idx == o.idx && hb == o.hb && pt == o.pt && bone == o.bone;
    }
};

// Angajmana ait durum: bırakınca bütünüyle sıfırlanır.
struct Engagement {
    Phase    phase   = Phase::Idle;
    bool     silent  = true;
    bool     settled = false;
    int      target  = -1;
    PointKey key;
    Ang      sent;                    // istenen mermi yönü
    Ang      vel;                     // nişan hızı (derece/sn)
    Ang      tgt_vel;                 // hedefin kendi hareketinden gelen açısal hız (derece/sn)
    Ang      own_vel;                 // bizim hareketimizden gelen
    Ang      prev_tgt;                // önceki komutta: hedefin açısı, noktası, göz
    float    prev_p[3]    = {};
    float    prev_eye[3]  = {};
    bool     prev_ok      = false;
    Ang      comp         = { 1.f, 1.f };   // punch telafi oranı (yumuşatılmış)
    Ang      slack;                   // kilit başında ekran - komut farkından kalan
    DWORD    react_until  = 0;
    DWORD    settle_until = 0;
    DWORD    lost_since   = 0;
    bool     lost         = false;
    DWORD    lock_time    = 0;
};
static Engagement s;

// Fare takibi: kilit bırakılsa da sürer.
struct Mouse {
    Ang   ref;
    bool  ref_ok   = false;
    Ang   hand;               // elin son net kayması
    float allow    = 0.f;     // sınıra eklenen pay (derece)
    float accum    = 0.f;     // bırakıldıktan sonra alınan yol
    DWORD accum_t  = 0;
    DWORD until    = 0;
    bool  released = false;
};
static Mouse s_mouse;

struct Recoil { float last_mag = 0.f; int count = 0; };
static Recoil s_recoil;

struct Fire {
    bool  has_shot = false;
    DWORD last_shot = 0;
    bool  tap_on    = false;
    DWORD tap_start = 0;
    float tap_mag   = 0.f;
    bool  held      = false;  // atış bekletiliyor
    bool  arrived   = false;  // bekletilirken nişan hedefe vardı
    bool  spent     = false;  // nişan varamadan süre doldu: bu basışta bir daha bekleme
    DWORD held_t    = 0;
};
static Fire s_fire;

struct Scope {
    int   tries     = 0;
    DWORD pulse_t   = 0;
    bool  was       = false;
    DWORD last_seen = 0;
};
static Scope s_scope;

static Ang  s_last_cmd;
static bool s_have_last_cmd = false;

static bool s_pin_ok = false;
static Ang  s_pin;

// Görünür kilidin cl.viewangles'ta ve ekranda bıraktığı pay. Kilit bırakılsa
// da sürer, punch ile birlikte söner.
struct Carry {
    float* view = nullptr;    // cl.viewangles
    Ang    comp;              // ekrandaki yön - cl.viewangles
    Ang    hidden;            // ekranda gösterilmeyen punch
    Ang    punch;             // önceki tick'in punch'ı
    float  left = 0.f;        // kalan süre (saniye), 0 = pay yok
};
static Carry s_carry;

static LONGLONG s_qpc_last = 0;

static void release() { s = Engagement{}; s_scope.tries = 0; }

// Tick'e ait girdiler
struct Ctx {
    uintptr_t hw;
    uint8_t*  ents;
    float*    va;
    float*    fwd;
    float*    side;
    uint16_t* buttons;
    DWORD     now;
    float     dt;          // saniye, 0.0005..0.05
    bool      dt_ok;       // önceki tick yakın (hız ölçümü yapılabilir)
    int       local_idx;
    int       local_team;
    float     eye[3];
    Ang       raw;         // kullanıcının komut açısı
    Ang       punch;       // oyunun bildiği, ekranda görünen geri tepme
    Ang       kick;        // sunucunun bu komutta kullanacağı geri tepme
    bullet::Shot shot;     // bu komutta çıkacak mermi
    bool      blind;       // mermi çıkardı ama hesabı birkaç ms sonra yapılabilecek
    bool      shoot;       // komut açısı mermiye göre: goal'e gider
    Ang       goal;        // merminin gitmesi istenen yön
    float     width;       // eğerken hesaba katılan saçılma genişliği
    float     bend_yaw;    // namlu gözün yanındaysa (çift Elite) yaw farkı
    Ang       ref;         // PSilent: kullanıcının mermi yönü (raw + kick)
                           // görünür mod: nişangâhın ekranda gösterdiği yön
};

static uint8_t* entity_at(const Ctx& c, int idx) {
    return c.ents + static_cast<size_t>(idx) * ENT_STRIDE;
}

template <typename T>
static T field(const uint8_t* ent, uintptr_t off) {
    return *reinterpret_cast<const T*>(ent + off);
}

static const float* vec(const uint8_t* ent, uintptr_t off) {
    return reinterpret_cast<const float*>(ent + off);
}

// Her tick ölçülür. Yalnız nişan alırken ölçülünce tepki/dürbün beklemesinden
// sonraki ilk adım 250 ms'lik zaman farkıyla hesaplanıp zıplıyordu.
static void measure_dt(Ctx& c) {
    static LONGLONG s_freq = 0;
    LARGE_INTEGER n;
    if (!s_freq) { QueryPerformanceFrequency(&n); s_freq = n.QuadPart; }
    QueryPerformanceCounter(&n);
    const float dt = s_qpc_last
        ? static_cast<float>(static_cast<double>(n.QuadPart - s_qpc_last) /
                             static_cast<double>(s_freq))
        : 1.f;
    s_qpc_last = n.QuadPart;
    c.dt    = clampf(dt, 0.0005f, 0.05f);
    c.dt_ok = dt < 0.1f;
    g_dbg_dt = c.dt * 1000.f;
}

// ------------------------------------------------------------------ açı yazma
static void rotate_movement(float old_yaw, float new_yaw, float* fwd, float* side) {
    if (!fwd || !side || (*fwd == 0.f && *side == 0.f)) return;
    const float d = (new_yaw - old_yaw) * D2R;
    const float cd = cosf(d), sd = sinf(d);
    const float f = *fwd, r = *side;
    *fwd  = f * cd - r * sd;
    *side = f * sd + r * cd;
}

static void remember_cmd(Ang a) {
    s_last_cmd      = a;
    s_have_last_cmd = true;
}

static void set_mouse_ref(Ang a) {
    s_mouse.ref    = a;
    s_mouse.ref_ok = true;
}

// Bu tick komuta dokunulmadı: kullanıcının açısı gidiyor.
static void leave_cmd(const Ctx& c) {
    remember_cmd(c.raw);
    set_mouse_ref(c.raw);
}

// Bir komutta en çok HARD_CAP_DEG.
static Ang capped(Ang a, Ang last) {
    const Ang   d = sub(a, last);
    const float m = mag(d);
    if (!cheats::g.lgt_reaim_bypass || m <= HARD_CAP_DEG) return a;
    const float k = HARD_CAP_DEG / m;
    return norm({ last.p + d.p * k, last.y + d.y * k });
}

// Kilitten kalan payın ekrana eklediği açı.
static Ang carry_view() {
    const Ang h = cheats::g.no_recoil ? Ang{} : s_carry.hidden;
    return { s_carry.comp.p - h.p, s_carry.comp.y - h.y };
}

// Payı punch ne kadar söndüyse o kadar azaltır ve farkı kullanıcının açısına
// ekler. Açı + pay sabit kaldığı için ekran yerinde durur. Ateş sürdükçe punch
// sönmez; süre sınırı payın o zaman da bitmesini sağlar.
static void pay_back(Ctx& c) {
    const float was = mag(s_carry.punch), now = mag(c.punch);
    s_carry.punch = c.punch;
    if (s_carry.left <= 0.f) return;

    const float left = s_carry.left > c.dt ? s_carry.left - c.dt : 0.f;
    float k = left / s_carry.left;
    if (now < was * k) k = now / was;
    s_carry.left = k > 0.f ? left : 0.f;

    const Ang back = { s_carry.comp.p * (1.f - k), s_carry.comp.y * (1.f - k) };
    s_carry.comp   = { s_carry.comp.p * k,   s_carry.comp.y * k };
    s_carry.hidden = { s_carry.hidden.p * k, s_carry.hidden.y * k };

    c.raw = norm({ c.raw.p + back.p, c.raw.y + back.y });
    c.va[0] = s_carry.view[0] = c.raw.p;
    c.va[1] = s_carry.view[1] = c.raw.y;
    s_mouse.ref = { s_mouse.ref.p + back.p, s_mouse.ref.y + back.y };
}

// Telafi oranını hedef değere yaklaştırır. Oran, geri tepme kontrolü devreye
// girince bir anda değişseydi nişan punch * fark kadar sıçrardı.
static void update_comp(const Ctx& c, bool recoil_on) {
    Ang want = { 1.f, 1.f };
    if (recoil_on) {
        want.p = clampf(cheats::g.lgt_recoil_pitch * 0.01f, 0.f, 2.f);
        want.y = clampf(cheats::g.lgt_recoil_yaw   * 0.01f, 0.f, 2.f);
    }
    const float k = 1.f - expf(-c.dt / COMP_TAU_S);
    s.comp.p += (want.p - s.comp.p) * k;
    s.comp.y += (want.y - s.comp.y) * k;
    s.slack.p -= s.slack.p * k;
    s.slack.y -= s.slack.y * k;
}

// Görünür kilit nişangâhın ekrandaki yerinden ve şu anki komuttan başlar. Ateş
// sürerken ikisi arasındaki fark telafiye eşit değildir; kalanı slack'e yazılıp
// eritilir, yoksa ekran ya da komut punch kadar sıçrardı.
static void start_visible(const Ctx& c) {
    s.sent = c.ref;
    const Ang d = sub(c.ref, c.raw);
    s.slack = { d.p - c.kick.p * s.comp.p, d.y - c.kick.y * s.comp.y };
}

// Sunucu mermiyi ileri + x*sağ + y*yukarı yönüne atar.
static Ang spread_dir(Ang a, float x, float y) {
    const float sp = sinf(a.p * D2R), cp = cosf(a.p * D2R);
    const float up = (y * cp - sp) / sqrtf(1.f + x * x + y * y);
    return norm({ -asinf(clampf(up, -1.f, 1.f)) * R2D,
                  a.y - atan2f(x, cp + y * sp) * R2D });
}

// spread_dir'in tersi: mermiyi `want` yönüne götüren açı.
static Ang against_spread(Ang want, float x, float y) {
    const float n = sqrtf(1.f + x * x / (1.f + y * y));
    const float p = atanf(y) + asinf(clampf(n * sinf(want.p * D2R), -1.f, 1.f));
    return norm({ p * R2D, want.y + atan2f(x, cosf(p) + y * sinf(p)) * R2D });
}

// Geri tepmenin telafi edilmeyen kısmı (geri tepme kontrolü %100'ün altındayken).
static Ang uncomp(const Ctx& c) {
    return { c.kick.p * (1.f - s.comp.p), c.kick.y * (1.f - s.comp.y) };
}

// Nişanı s.sent'te tutan komut açısı.
static Ang steady_cmd(const Ctx& c) {
    return norm({ s.sent.p - c.kick.p * s.comp.p - s.slack.p,
                  s.sent.y - c.kick.y * s.comp.y - s.slack.y });
}

// Gönderilecek açı. Mermi çıkacaksa onu c.goal'e götürür.
static Ang aim_cmd(const Ctx& c) {
    Ang cmd = steady_cmd(c);
    if (c.shoot) {
        const Ang up = uncomp(c);
        Ang shot = { c.goal.p + up.p, c.goal.y + up.y };
        if (c.shot.known)
            shot = against_spread({ shot.p, shot.y + c.bend_yaw }, c.shot.x * c.width, c.shot.y * c.width);
        cmd = norm({ shot.p - c.kick.p, shot.y - c.kick.y });
    }
    return s_have_last_cmd ? capped(cmd, s_last_cmd) : cmd;
}

// Nişanı komuta (ve görünür modda kameraya) yazan tek yer.
static void write_aim(Ctx& c) {
    const Ang cmd = aim_cmd(c);
    remember_cmd(cmd);

    rotate_movement(c.va[1], cmd.y, c.fwd, c.side);
    c.va[0] = cmd.p;
    c.va[1] = cmd.y;

    if (s.silent) {
        set_mouse_ref(c.raw);
    } else {
        const Ang view = s_mouse.ref_ok ? capped(steady_cmd(c), s_mouse.ref) : steady_cmd(c);
        float* cva = reinterpret_cast<float*>(
                         c.hw + sdk::offsets::hw::RVA_CL_VIEWANGLES);
        cva[0] = view.p;
        cva[1] = view.y;
        set_mouse_ref(view);
        s_pin    = s.sent;
        s_pin_ok = true;
        s_carry  = { cva, sub(s.sent, view), c.punch, c.punch, CARRY_MAX_S };
    }
}

// ------------------------------------------------------------------ entity
static int entity_team(uintptr_t hw, int idx) {
    // curstate.team uzak oyuncularda gelmiyor; takım önbellekten okunur.
    const sdk::pinfo::Info& pi = sdk::pinfo::get(hw, idx);
    return (pi.valid && (pi.team == 1 || pi.team == 2)) ? pi.team : 0;
}

static bool entity_visible_model(const uint8_t* ent) {
    using namespace sdk::offsets::hw::entity;
    return field<int>(ent, player) != 0 &&
           field<int>(ent, curstate_modelindex) != 0 &&
           !(field<int>(ent, curstate_effects) & EF_NODRAW);
}

// Canlı, güncel ve konumu tutarlı mı? (Ölüler, son paketlerde olmayan oyuncunun
// eski kopyası ve ışınlanma anındaki kopyalar elenir.)
static bool entity_usable(uintptr_t hw, int idx, const uint8_t* ent) {
    using namespace sdk::offsets::hw::entity;
    if (sdk::player_dead(hw, idx, ent) || sdk::player_lag(hw, ent) > AWAY_MAX_S) return false;
    const float* o  = vec(ent, origin);
    const float* co = vec(ent, curstate_origin);
    if (!finite3(o) || !finite3(co)) return false;
    if (dist2(o, co) > ORIGIN_DIFF_MAX * ORIGIN_DIFF_MAX) return false;
    return sdk::player_net_fresh(hw, ent, MSG_MAX_AGE_S);
}

static bool target_alive(const Ctx& c, int idx) {
    if (idx < 1 || idx > MAX_PLAYERS) return false;
    const uint8_t* ent = entity_at(c, idx);
    return entity_visible_model(ent) && entity_usable(c.hw, idx, ent);
}

static void scale_to(float v[3], float limit) {
    const float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > limit) {
        const float k = limit / l;
        v[0] *= k; v[1] *= k; v[2] *= k;
    }
}

static void predict_lead(const uint8_t* ent, float out[3]) {
    using namespace sdk::offsets::hw::entity;
    constexpr uintptr_t STATE_MSG_TIME = 8, STATE_ORIGIN = 16;   // entity_state_t

    out[0] = out[1] = out[2] = 0.f;
    if (!cheats::g.lgt_pred) return;
    const float sec = clampf(static_cast<float>(cheats::g.lgt_pred_ms), 0.f, 200.f) * 0.001f;

    const float* nv = vec(ent, curstate_velocity);
    float v[3] = { nv[0], nv[1], nv[2] };
    if (!finite3(v)) return;

    if (v[0] == 0.f && v[1] == 0.f && v[2] == 0.f) {
        // Hız ağdan gelmediyse son iki ağ durumundan türet.
        const float* cur  = vec(ent, curstate_origin);
        const float* prev = vec(ent, prevstate + STATE_ORIGIN);
        if (!finite3(prev) || dist2(cur, prev) >= 128.f * 128.f) return;
        float dt = field<float>(ent, curstate_msg_time) -
                   field<float>(ent, prevstate + STATE_MSG_TIME);
        if (!(dt >= 0.005f && dt <= 0.50f)) dt = 1.f / 36.f;
        for (int k = 0; k < 3; ++k) v[k] = (cur[k] - prev[k]) / dt;
    }

    const float h = len2d(v[0], v[1]);
    if (h > LEAD_MAX_SPEED_H) {
        v[0] *= LEAD_MAX_SPEED_H / h;
        v[1] *= LEAD_MAX_SPEED_H / h;
    }
    scale_to(v, LEAD_MAX_SPEED);
    for (int k = 0; k < 3; ++k) out[k] = v[k] * sec;
    scale_to(out, LEAD_MAX_UNITS);
}

// ------------------------------------------------------------------ hedef seçimi
struct Aim {
    bool     valid = false;
    PointKey key;
    float    p[3]  = {};      // ekrandaki nokta
    Ang      ang;             // ona bakan açı
    Ang      hit;             // aynı noktanın sunucudaki yerine bakan açı
    float    dist  = 0.f;     // gözden noktaya
    float    score = 0.f;     // küçük = iyi

    // Nişanın izlediği açı. PSilent'te ekran kıpırdamaz, doğrudan merminin
    // gideceği yere bakılır; o, paketten pakete sıçradığı için ekranda titrerdi.
    Ang follow() const { return s.silent ? hit : ang; }
};

static bool hitbox_enabled(int hb) {
    switch (hb) {
        case HB_HEAD:    return cheats::g.lgt_hit_head;
        case HB_CHEST:   return cheats::g.lgt_hit_chest;
        case HB_STOMACH: return cheats::g.lgt_hit_stomach;
        case HB_LEGS:    return cheats::g.lgt_hit_legs;
        default:         return false;
    }
}

// Kemik ya da tahmin noktası gerçekten bu oyuncunun gövdesinde mi?
static bool near_body(const float p[3], const float o[3]) {
    return finite3(p) && dist2(p, o) <= 80.f * 80.f && fabsf(p[2] - o[2]) <= 60.f;
}

static bool angle_to(const float eye[3], const float p[3], Ang& a, float& dist) {
    const float x = p[0] - eye[0], y = p[1] - eye[1], z = p[2] - eye[2];
    const float h = len2d(x, y);
    dist = sqrtf(h * h + z * z);
    if (h < 1.f || dist > MAX_RANGE) return false;
    a = { -atan2f(z, h) * R2D, atan2f(y, x) * R2D };
    return true;
}

static bool point_open(const Ctx& c, const float p[3], int idx) {
    return !cheats::g.lgt_visible || sdk::trace::visible(c.hw, c.eye, p, idx);
}

struct Center { bool ok = false, bone = false; float p[3] = {}, hit[3] = {}; float off = 0.f; };

// Merkezden d kadar kaymış nokta. Görünürlüğe sunucudaki yerinden bakılır: mermi
// oraya gider.
static bool point_at(const Ctx& c, const PointKey& key, const Center& m, const float d[3],
                     const float o[3], Aim& a, float hit[3])
{
    a.key = key;
    for (int k = 0; k < 3; ++k) {
        a.p[k] = m.p[k] + d[k];
        hit[k] = m.hit[k] + d[k];
    }
    float far_;
    return near_body(a.p, o) && angle_to(c.eye, a.p, a.ang, far_) &&
           angle_to(c.eye, hit, a.hit, a.dist);
}

// Bölgenin merkezi görünüyorsa orası; değilse (multipoint) nişangâha en yakın
// görünen kenar noktası. Merkez önce denenir: kenar noktalarını açıya göre
// yarıştırmak nişanı kafanın boyun tarafına çekiyor ve noktalar arasında
// zıplatıyordu.
static bool pick_point(const Ctx& c, int idx, int hb, const Center& m,
                       const float o[3], Aim& out)
{
    static constexpr float DIRS[7][3] = { { 0, 0, 0 },
        { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 },
    };
    const float r = HBOX_HALF[hb] * clampf(cheats::g.lgt_mp_scale, 50.f, 100.f) * 0.01f;
    float best = 1e9f;
    for (int k = 0; k < 7; ++k) {
        const float d[3] = { DIRS[k][0] * r, DIRS[k][1] * r, DIRS[k][2] * r };
        Aim   a;
        float hit[3];
        if (point_at(c, { idx, hb, k, m.bone }, m, d, o, a, hit)) {
            float score = mag(sub(a.ang, c.ref));
            if (a.key == s.key) score -= 0.6f;           // seçili noktada kal
            if (score < best && point_open(c, hit, idx)) {
                best      = score;
                out       = a;
                out.valid = true;
            }
        }
        if (k == 0 && (out.valid || !cheats::g.lgt_multipoint)) break;
    }
    return out.valid;
}

static Aim eval_entity(const Ctx& c, int idx, float fov) {
    using namespace sdk::offsets::hw;
    Aim none;
    ++g_dbg_ent_scan;

    const uint8_t* ent = entity_at(c, idx);
    if (!entity_visible_model(ent)) return none;
    ++g_dbg_ent_model;
    if (!entity_usable(c.hw, idx, ent)) return none;
    ++g_dbg_ent_alive;

    const int team = entity_team(c.hw, idx);
    if (cheats::g.lgt_team_filter && !sdk::pinfo::is_enemy(c.local_team, team)) return none;
    ++g_dbg_ent_team;

    const float* o = vec(ent, entity::origin);
    const bool crouched = field<int>(ent, entity::curstate_usehull) == 1;
    const sdk::bones::Entry* bones = sdk::bones::get(c.hw, idx, BONE_MAX_AGE_S);
    float lead[3];
    predict_lead(ent, lead);

    // Oyuncu, işaretli bölgelerinden biri konideyse adaydır.
    Center m[HB_COUNT];
    float nearest = 1e9f;
    for (int hb = 0; hb < HB_COUNT; ++hb) {
        if (!hitbox_enabled(hb)) continue;
        Center& q = m[hb];
        q.bone = bones && (bones->mask & (1u << hb)) && near_body(bones->pt[hb], o);
        if (q.bone) for (int k = 0; k < 3; ++k) q.p[k] = bones->pt[hb][k];
        else        sdk::hb_fallback::point(ent, o, hb, crouched, q.p);
        sdk::hitpoint::get(c.hw, idx, ent, hb, q.p, q.hit);
        for (int k = 0; k < 3; ++k) { q.p[k] += lead[k]; q.hit[k] += lead[k]; }

        Ang a; float far_;
        q.ok = near_body(q.p, o) && angle_to(c.eye, q.p, a, far_);
        if (!q.ok) continue;
        q.off = mag(sub(a, c.ref));
        if (q.off < nearest) nearest = q.off;
    }
    if (nearest > fov && !(fov >= 179.999f && nearest < 1e9f)) return none;
    ++g_dbg_ent_fov;

    // Kafa işaretliyse ve açıksa her zaman kafa: açısal yakınlık yarışına
    // girmez, yoksa nişangâh gövdedeyken göğse kilitlenirdi. Kafa kapalıysa
    // öteki işaretli bölgelerden nişangâha en yakın açık olan seçilir.
    Aim best;
    if (m[HB_HEAD].ok) pick_point(c, idx, HB_HEAD, m[HB_HEAD], o, best);
    if (!best.valid) {
        float best_off = 1e9f;
        for (int hb = HB_CHEST; hb < HB_COUNT; ++hb) {
            if (!m[hb].ok) continue;
            float off = m[hb].off;
            if (idx == s.key.idx && hb == s.key.hb) off -= 0.35f;
            Aim a;
            if (off >= best_off || !pick_point(c, idx, hb, m[hb], o, a)) continue;
            best_off = off;
            best     = a;
        }
    }
    if (!best.valid) return none;
    ++g_dbg_ent_vis;

    best.score = (cheats::g.lgt_priority == 1) ? sqrtf(dist2(o, c.eye)) : nearest;
    return best;
}

static Aim pick_target(const Ctx& c, float fov) {
    Aim best, current;
    for (int i = 1; i <= MAX_PLAYERS; ++i) {
        if (i == c.local_idx) continue;
        const Aim a = eval_entity(c, i, fov);
        if (!a.valid) continue;
        if (i == s.target) current = a;
        if (!best.valid || a.score < best.score) best = a;
    }
    // Kilitli hedefte kal; ancak belirgin biçimde daha iyi biri varsa değiştir.
    if (current.valid) {
        const float tol = (cheats::g.lgt_priority == 1) ? best.score * 0.20f + 32.f : 3.f;
        if (current.score <= best.score + tol) return current;
    }
    return best;
}

// ------------------------------------------------------------------ geri tepme / tapping
static bool update_recoil(Ang punch) {
    if (!cheats::g.lgt_recoil) { s_recoil = Recoil{}; return false; }
    const float m = fabsf(punch.p) + fabsf(punch.y);
    if (m > s_recoil.last_mag + 0.05f) ++s_recoil.count;
    else if (m < 0.1f)                 s_recoil.count = 0;
    s_recoil.last_mag = m;
    return m > 0.1f && s_recoil.count >= cheats::g.lgt_recoil_start;
}

// Son atıştan sonra punch sönene ya da süre dolana kadar bekle. Punch'ın
// artması yeni bir atış demektir ve süreyi baştan başlatır; eskiden süre bir
// kez dolunca punch sönene kadar tapping spreye dönüyordu.
static bool tap_waiting(Ang punch, DWORD now) {
    const float m = mag(punch);
    if (m <= 0.1f) {
        s_fire.tap_on  = false;
        s_fire.tap_mag = 0.f;
        return false;
    }
    if (!s_fire.tap_on || m > s_fire.tap_mag + 0.05f) {
        s_fire.tap_on    = true;
        s_fire.tap_start = now;
    }
    s_fire.tap_mag = m;
    return now - s_fire.tap_start <= TAP_WAIT_MS;
}

// ------------------------------------------------------------------ autoscope
static bool contains_ci(const char* str, const char* needle) {
    for (int i = 0; i < 60 && str[i]; ++i) {
        int j = 0;
        while (needle[j] && i + j < 63) {
            char ch = str[i + j];
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
            if (ch != needle[j]) break;
            ++j;
        }
        if (!needle[j]) return true;
    }
    return false;
}

static bool weapon_is_sniper(uintptr_t hw) {
    using Fn = uint8_t*(__cdecl*)();
    constexpr int IX_GET_VIEWMODEL = 52;       // cl_enginefunc_t sırası
    __try {
        Fn fn = reinterpret_cast<Fn*>(hw + sdk::offsets::hw::RVA_GENGFUNCS)[IX_GET_VIEWMODEL];
        const uint8_t* vm = fn ? fn() : nullptr;
        if (!vm) return false;
        const char* name = *reinterpret_cast<const char* const*>(
                               vm + sdk::offsets::hw::entity::model_ptr);
        return name && (contains_ci(name, "v_awp")   || contains_ci(name, "v_scout") ||
                        contains_ci(name, "v_sg550") || contains_ci(name, "v_g3sg1"));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Zoom açılana kadar true döner (nişan ve ateş bekler).
static bool autoscope_waiting(Ctx& c) {
    if (!cheats::g.lgt_autoscope || !weapon_is_sniper(c.hw)) {
        s_scope = Scope{};
        return false;
    }
    if (sdk::localview::fov() < 56.f) {
        s_scope.tries     = 0;
        s_scope.was       = true;
        s_scope.last_seen = c.now;
        return false;
    }
    // Atıştan sonra oyun zoom'u kendisi geri açar; araya girilirse kapanır.
    if (s_scope.was && c.now - s_scope.last_seen < SCOPE_RESUME_MS) return false;
    s_scope.was = false;

    if (s_scope.tries == 0 || c.now - s_scope.pulse_t >= SCOPE_WAIT_MS) {
        if (s_scope.tries >= SCOPE_TRIES) return false;   // açılmıyor, engelleme
        ++s_scope.tries;
        s_scope.pulse_t = c.now;
    }
    if (c.now - s_scope.pulse_t < SCOPE_PULSE_MS) *c.buttons |= IN_ATTACK2;
    *c.buttons &= ~IN_ATTACK;
    return true;
}

// ------------------------------------------------------------------ yay
// Kritik sönümlü yayın kapalı çözümü (her kare süresinde kararlı).
//   e: şimdiki hata (hedef - nişan), u: hedefin hızı, v: nişan hızı.
// Son komut hedefin ÖNCEKİ yerine göre verilmişti; aradaki u*dt hata değil,
// hedefin bu karedeki hareketidir. Çıkarılmazsa nişan hep bir kare önde gider.
static void spring_axis(float e, float u, float dt, float w, float& v, float& step) {
    const float a  = e - u * dt;
    const float b  = w * a + u - v;
    const float f  = expf(-w * dt);
    step = e - (a + b * dt) * f;
    v    = clampf(u + (w * a - b + w * b * dt) * f, -MAX_AIM_SPEED, MAX_AIM_SPEED);
}

static float spring_omega(float smooth) {
    return SPRING_NUM / (clampf(smooth, 1.f, 30.f) + SPRING_DEN);
}

// Önceki komuttan beri biz yer değiştirdiğimiz için hedefin açısı ne kadar
// değişti? Bu kesin bilinir. Hedefin hareketiyle birlikte ölçülüp süzülünce
// nişan zıplarken ve yön değiştirirken 3 dereceye kadar geride kalıyordu.
static Ang own_motion(const Ctx& c) {
    Ang   was, now;
    float d;
    if (!s.prev_ok || !c.dt_ok || !angle_to(s.prev_eye, s.prev_p, was, d) ||
        !angle_to(c.eye, s.prev_p, now, d)) return Ang{};
    const Ang a = sub(now, was);
    return mag(a) <= MAX_OWN_DEG ? a : Ang{};
}

// Hedefin hızını ölçer, own_motion'ı döndürür.
static Ang update_target_velocity(const Ctx& c, const Aim& t) {
    const Ang   own = own_motion(c);
    const float k   = 1.f - expf(-c.dt / TGT_VEL_TAU_S);
    if (s.prev_ok && c.dt_ok) {
        s.own_vel.p += (own.p / c.dt - s.own_vel.p) * k;
        s.own_vel.y += (own.y / c.dt - s.own_vel.y) * k;
    }
    if (s.prev_ok && c.dt_ok && t.key == s.key) {
        const Ang d = sub(t.ang, { s.prev_tgt.p + own.p, s.prev_tgt.y + own.y });
        const Ang v = { d.p / c.dt, d.y / c.dt };
        if (fabsf(v.p) <= MAX_TGT_SPEED && fabsf(v.y) <= MAX_TGT_SPEED) {
            s.tgt_vel.p += (v.p - s.tgt_vel.p) * k;
            s.tgt_vel.y += (v.y - s.tgt_vel.y) * k;
        }
    } else if (!c.dt_ok) {
        s.tgt_vel = s.own_vel = Ang{};
    }
    s.key      = t.key;
    s.prev_tgt = t.ang;
    memcpy(s.prev_p,   t.p,   sizeof(s.prev_p));
    memcpy(s.prev_eye, c.eye, sizeof(s.prev_eye));
    s.prev_ok  = true;
    return own;
}

// ReAimDetector adım sınırı (uzak hedefte). own: adımın yaya ait olmayan kısmı.
static bool limit_step(const Ctx& c, float smooth, float dist, Ang own, Ang& step) {
    if (!cheats::g.lgt_reaim_bypass) return false;
    const float sm = clampf(smooth, 0.f, 10.f);
    if (dist < 268.f - 25.f * sm) return false;

    const float v        = 10.f - sm;
    const float strength = cheats::g.lgt_ac_strength * 0.01f;
    const float lim_y    = (v * 0.38f + 1.2f) * strength;
    const float lim_p    = (v * 0.16f + 1.0f) * strength;
    const float rad_sq   = (v * 0.80f + 1.5f) * strength;

    const Ang want = step;
    step.p = clampf(step.p, -lim_p, lim_p);
    step.y = clampf(step.y, -lim_y, lim_y);
    const float len2 = step.p * step.p + step.y * step.y;
    if (len2 > rad_sq) {
        const float k = rad_sq / len2;
        step.p *= k;
        step.y *= k;
    }
    // Hız yalnız kırpılan adımda düzeltilir; her karede ezilirse yay ivmesini
    // kaybeder.
    if (step.p != want.p) s.vel.p = clampf((step.p - own.p) / c.dt, -MAX_AIM_SPEED, MAX_AIM_SPEED);
    if (step.y != want.y) s.vel.y = clampf((step.y - own.y) / c.dt, -MAX_AIM_SPEED, MAX_AIM_SPEED);
    return true;
}

// snap: PSilent'te ateş ederken. Ekran kıpırdamadığı için yumuşatmanın
// görüneceği yer yoktur, mermiyi ise yolda bırakır.
static void step_towards(const Ctx& c, const Aim& t, float smooth, bool snap) {
    const Ang   own = update_target_velocity(c, t);
    const Ang   e   = sub(t.follow(), { s.sent.p + own.p, s.sent.y + own.y });
    const float rem = mag(e);

    if (!s.settled && rem <= SETTLE_DEG) {
        s.settled      = true;
        s.settle_until = c.now + LOCK_SETTLE_MS;
    }

    // Uzakta seçilen yumuşaklık, yaklaştıkça artan frekans: kuyruk uzamaz.
    const float nk = clampf(1.f - rem / SPRING_NEAR, 0.f, 1.f);
    float w = spring_omega(smooth) * (1.f + 3.f * nk * nk);
    if (s.settled && w < LOCK_OMEGA * nk) w = LOCK_OMEGA * nk;
    g_dbg_factor = w;

    Ang step;
    spring_axis(e.p, s.tgt_vel.p, c.dt, w, s.vel.p, step.p);
    spring_axis(e.y, s.tgt_vel.y, c.dt, w, s.vel.y, step.y);
    if (snap) {
        step  = e;
        s.vel = s.tgt_vel;
    }
    step = { step.p + own.p, step.y + own.y };
    g_dbg_ac_blocked = limit_step(c, smooth, t.dist, own, step);

    s.sent = norm({ s.sent.p + step.p, s.sent.y + step.y });
}

// ------------------------------------------------------------------ fareyle bırakma
// Kilitliyken el hedeften bilerek uzaklaşıyor mu?
static bool hand_leaves(const Ctx& c, Ang moved) {
    const float k = expf(-c.dt / MOUSE_TAU_S);
    s_mouse.hand = { (s_mouse.hand.p + moved.p) * k, (s_mouse.hand.y + moved.y) * k };

    const float need = mag({ s.tgt_vel.p + s.own_vel.p, s.tgt_vel.y + s.own_vel.y }) *
                           MOUSE_TAU_S * MOUSE_PACE_GAIN +
                       mag(c.punch) * MOUSE_PUNCH_GAIN;
    s_mouse.allow *= expf(-c.dt / MOUSE_ALLOW_TAU_S);
    if (s_mouse.allow < need) s_mouse.allow = need;
    return mag(s_mouse.hand) > MOUSE_RELEASE_DEG + s_mouse.allow;
}

static bool mouse_release(const Ctx& c) {
    const Ang moved = s_mouse.ref_ok ? sub(c.raw, s_mouse.ref) : Ang{};

    if (s_mouse.released && !before(c.now, s_mouse.until)) s_mouse.released = false;

    bool leave = false;
    if (s_mouse.released) {
        // El oynadıkça serbest kalma süresi uzar.
        if (c.now - s_mouse.accum_t > MOUSE_WINDOW_MS) s_mouse.accum = 0.f;
        if (mag(moved) > MOUSE_NOISE_DEG) {
            s_mouse.accum  += mag(moved);
            s_mouse.accum_t = c.now;
        }
        leave = s_mouse.accum >= MOUSE_EXTEND_DEG;
    } else if (!s.silent && s.phase == Phase::Track && s.settled &&
               !before(c.now, s.settle_until)) {
        leave = hand_leaves(c, moved);
    } else {
        s_mouse.hand  = Ang{};
        s_mouse.allow = 0.f;
    }
    if (leave) {
        s_mouse.hand     = Ang{};
        s_mouse.accum    = 0.f;
        s_mouse.released = true;
        s_mouse.until    = c.now + MOUSE_HOLD_MS;
    }
    return s_mouse.released;
}

// ------------------------------------------------------------------ hedef yok
// Bekletilen tetik kaybolmasın ve geç çıkmasın: kilit bırakılıyorsa atış şimdi.
static void let_go(Ctx& c) {
    if (s_fire.held) *c.buttons |= IN_ATTACK;
    s_fire.held = false;
}

static void handle_no_target(Ctx& c) {
    let_go(c);
    const bool firing = (*c.buttons & IN_ATTACK) != 0;

    if (s.phase == Phase::Idle) { leave_cmd(c); return; }

    // Direk arkası / paket gecikmesi: hedef hayattaysa kısa süre yerinde kal.
    if (s.phase != Phase::Return && target_alive(c, s.target)) {
        if (!s.lost) { s.lost = true; s.lost_since = c.now; }
        if (c.now - s.lost_since <= LOST_GRACE_MS) {
            s.vel     = Ang{};
            s.prev_ok = false;
            if (s.phase == Phase::React && !s.silent) leave_cmd(c);
            else                                      write_aim(c);
            return;
        }
    }

    // Görünür modda ekran s.sent'te kalır, telafi payını pay_back geri verir.
    if (!s.silent) { release(); leave_cmd(c); return; }

    // PSilent: komut açısını kullanıcının yönüne yumuşakça döndür.
    s.phase   = Phase::Return;
    s.target  = -1;
    s.key     = PointKey{};
    s.prev_ok = false;
    s.settled = false;
    s.tgt_vel = s.own_vel = Ang{};

    const float w = spring_omega(cheats::g.lgt_smooth);
    g_dbg_factor = w;
    const Ang e = sub(c.ref, s.sent);
    Ang step;
    spring_axis(e.p, 0.f, c.dt, w, s.vel.p, step.p);
    spring_axis(e.y, 0.f, c.dt, w, s.vel.y, step.y);
    if (firing) { step = e; s.vel = Ang{}; }     // mermi nişangâha gitsin
    s.sent = norm({ s.sent.p + step.p, s.sent.y + step.y });

    if (mag(sub(c.ref, s.sent)) < SETTLE_DEG) { release(); leave_cmd(c); return; }
    write_aim(c);
}

// ------------------------------------------------------------------ yeni hedef
static void start_target(const Ctx& c, const Aim& t) {
    const bool fresh = s.phase == Phase::Idle;
    if (fresh) {
        s.silent = cheats::g.lgt_psilent;
        s.sent   = c.ref;
    }
    s.phase       = Phase::React;
    s.target      = t.key.idx;
    s.key         = t.key;
    s.settled     = false;
    s.prev_ok     = false;
    s.tgt_vel     = s.own_vel = Ang{};
    s.lock_time   = c.now;
    s.react_until = c.now + static_cast<DWORD>(cheats::g.lgt_react > 0 ? cheats::g.lgt_react : 0);
}

// ------------------------------------------------------------------ ateş
// Mermi hedefe gitmeyecekse atışı en çok HOLD_MS beklet: nişan yoldadır ya da bu
// komutun saçılması açı sınırından büyük bir eğim istiyordur. Kısa tıklama da
// kaybolmaz.
static void hold_shot(Ctx& c, bool arrived, bool good) {
    const bool pressed = (*c.buttons & IN_ATTACK) != 0;
    if (!pressed && !s_fire.held) { s_fire.spent = false; return; }

    // Bekletilecek mermi yok: silah hazır değil. Tetik burada bırakılırsa
    // tabanca basılı tutulurken yeniden ateş ederdi.
    if (c.shot.known && !c.shot.possible) { s_fire.held = false; return; }

    if (good || (s_fire.spent && !arrived)) {
        *c.buttons  |= IN_ATTACK;
        s_fire.held  = false;
        return;
    }
    if (!s_fire.held || arrived != s_fire.arrived) {
        s_fire.held    = true;
        s_fire.arrived = arrived;
        s_fire.held_t  = c.now;
    }
    if (c.now - s_fire.held_t >= HOLD_MS) {
        *c.buttons  |= IN_ATTACK;
        s_fire.held  = false;
        s_fire.spent = !arrived;
    } else {
        *c.buttons &= ~IN_ATTACK;
    }
}

// a yönüne giden mermi noktayı kafaya girecek kadar yakından geçer mi?
static bool hits(const Ctx& c, const Aim& t, Ang a) {
    const Ang   e = sub(a, { t.hit.p, t.hit.y + c.bend_yaw });
    const float r = t.dist * D2R, miss = MISS * HBOX_HALF[t.key.hb] / HBOX_HALF[HB_HEAD];
    return fabsf(e.p) * r <= miss && fabsf(e.y) * r * cosf(t.hit.p * D2R) <= miss;
}

// Sunucuda saçılma genişliği `width` ise bu komutun mermisi kafaya girer mi?
static bool lands(const Ctx& c, const Aim& t, float width) {
    const Ang cmd = aim_cmd(c), up = uncomp(c);
    const Ang way = spread_dir({ cmd.p + c.kick.p, cmd.y + c.kick.y },
                               c.shot.x * width, c.shot.y * width);
    return hits(c, t, { way.p - up.p, way.y - up.y });
}

// Eğimi seçer. Genişlik kesin değilse önce iki uca da uyan komut aranır; kısa
// sürede çıkmazsa en olası değerle yetinilir.
static bool fit_spread(Ctx& c, const Aim& t) {
    c.width = (c.shot.lo + c.shot.hi) * 0.5f;
    if (lands(c, t, c.shot.lo) && lands(c, t, c.shot.hi)) return true;
    c.width = c.shot.width;
    return s_fire.held && s_fire.arrived && c.now - s_fire.held_t >= SPREAD_BOTH_MS &&
           lands(c, t, c.width);
}

static bool autoshoot_due(const Ctx& c) {
    if (!cheats::g.lgt_autoshoot) return false;
    const DWORD delay    = cheats::g.lgt_shoot_delay   > 0  ? cheats::g.lgt_shoot_delay   : 0;
    const DWORD interval = cheats::g.lgt_shot_interval > 20 ? cheats::g.lgt_shot_interval : 20;
    return c.now - s.lock_time >= delay &&
           !(s_fire.has_shot && c.now - s_fire.last_shot < interval);
}

static void decide_fire(Ctx& c, const Aim& t) {
    const float reach = clampf(atanf(HBOX_HALF[t.key.hb] / (t.dist > 1.f ? t.dist : 1.f)) * R2D,
                               0.25f, 3.f);
    const bool  over  = mag(sub(t.follow(), s.sent)) <= reach;      // nişangâh bölgenin üstünde
    c.goal = over && !s.silent ? t.hit : Ang{ s.sent.p - s.slack.p, s.sent.y - s.slack.y };

    bool arrived = over, good = over && !c.blind;
    if (c.shoot && c.shot.known) {
        if (s.silent) arrived = hits(c, t, { s.sent.p, s.sent.y + c.bend_yaw });
        good = fit_spread(c, t) && c.shot.sure;
    }

    const bool tap_wait = cheats::g.lgt_tapping && tap_waiting(c.punch, c.now);
    if (tap_wait) {
        *c.buttons &= ~IN_ATTACK;
        s_fire.held = false;
    } else if (s.silent) {
        hold_shot(c, arrived, good);
    } else {
        // Nişangâhın varması beklenmez: ekranda hedefte değilse mermi hemen çıkar.
        hold_shot(c, true, good || !arrived);
    }

    if (tap_wait || !good || !autoshoot_due(c)) return;
    *c.buttons |= IN_ATTACK;
    s_fire.last_shot = c.now;
    s_fire.has_shot  = true;
    ++g_dbg_shots;
}

// ------------------------------------------------------------------ dış arayüz
void adjust_camera(float angles[2]) {
    if (s_pin_ok && !cheats::g.lgt_psilent) {
        angles[0] = s_pin.p;
        angles[1] = s_pin.y;
    } else if (s_carry.left > 0.f) {
        const Ang a = carry_view();
        angles[0] += a.p;
        angles[1] += a.y;
    }
}

// Gönderilmiş bir komutta tetik basılı mıydı?
static bool sent_attack(uintptr_t hw, int seq) {
    using namespace sdk::offsets::hw;
    const int      mask = *reinterpret_cast<const int*>(hw + RVA_CL_SEQ_MASK);
    const uint8_t* cmd  = reinterpret_cast<const uint8_t*>(hw + RVA_CL_COMMANDS + 76u * (seq & mask));
    return (field<uint16_t>(cmd, 30) & IN_ATTACK) != 0;
}

static bool local_can_aim(const Ctx& c) {
    using namespace sdk::offsets::hw;
    const int view = *reinterpret_cast<const int*>(c.hw + RVA_CL_VIEWENTITY);
    if (view >= 1 && view <= MAX_PLAYERS && view != c.local_idx) return false;
    // Yalnız yürüyen oyuncu: ölürken 6, ölü/izleyicide 0 ya da 8, merdivende 5
    // (GoldSrc bakılan yöne tırmanır).
    return field<int>(entity_at(c, c.local_idx), entity::curstate_movetype) == MOVETYPE_WALK;
}

void tick(uintptr_t hw, Cmd& cmd, float punch_pitch, float punch_yaw)
{
    using namespace sdk::offsets::hw;
    using cheats::g;

    s_pin_ok         = false;
    g_dbg_target     = -1;
    g_dbg_hitbox     = -1;
    g_dbg_ent_scan   = g_dbg_ent_model = g_dbg_ent_alive = 0;
    g_dbg_ent_team   = g_dbg_ent_fov   = g_dbg_ent_vis   = 0;
    g_dbg_factor     = 0.f;
    g_dbg_ac_blocked = false;
    g_dbg_psilent    = g.lgt_psilent;

    if (!hw || !cmd.viewangles || !cmd.buttons) return;

    Ctx c{};
    c.hw      = hw;
    c.ents    = *reinterpret_cast<uint8_t**>(hw + RVA_CL_ENTITIES_PTR);
    c.va      = cmd.viewangles;
    c.fwd     = cmd.forwardmove;
    c.side    = cmd.sidemove;
    c.buttons = cmd.buttons;
    c.now     = GetTickCount();
    c.raw     = { c.va[0], c.va[1] };
    c.punch   = c.kick = { punch_pitch, punch_yaw };
    measure_dt(c);
    pay_back(c);

    const int seq = *reinterpret_cast<const int*>(hw + RVA_CL_SEQ_OUTGOING);
    float kick[2];
    if (bullet::punch_for(seq, c.dt, kick)) c.kick = { kick[0], kick[1] };
    c.shot  = bullet::next(seq, c.dt, *c.buttons, (c.fwd && *c.fwd != 0.f) || (c.side && *c.side != 0.f));
    c.blind = c.shot.soon && !(c.shot.semi && sent_attack(hw, seq - 1));

    const Ang seen = g.lgt_psilent ? c.kick : (g.no_recoil ? Ang{} : c.punch);
    const Ang kept = g.lgt_psilent ? Ang{} : carry_view();
    c.ref = norm({ c.raw.p + seen.p + kept.p, c.raw.y + seen.y + kept.y });

    c.local_idx = *reinterpret_cast<const int*>(hw + RVA_CL_PLAYERNUM) + 1;
    if (!c.ents || c.local_idx < 1 || c.local_idx > MAX_PLAYERS || !local_can_aim(c)) {
        release();
        s_fire = Fire{};
        leave_cmd(c);
        return;
    }
    if (s.phase != Phase::Idle && s.silent != g.lgt_psilent) release();

    if (mouse_release(c)) {
        let_go(c);
        release();
        leave_cmd(c);
        return;
    }

    const uint8_t* local  = entity_at(c, c.local_idx);
    const float*   lo     = vec(local, entity::origin);
    const bool     ducked = (*c.buttons & IN_DUCK) ||
                            field<int>(local, entity::curstate_usehull) == 1;
    c.eye[0] = lo[0];
    c.eye[1] = lo[1];
    c.eye[2] = lo[2] + sdk::localview::eye_height(hw, ducked);
    if (c.shot.eye_ok) memcpy(c.eye, c.shot.eye, sizeof(c.eye));
    c.local_team = entity_team(hw, c.local_idx);

    const bool recoil_on = update_recoil(c.punch);
    update_comp(c, recoil_on && s.phase == Phase::Track);

    const float fov = (recoil_on && g.lgt_recoil_fov > 0.5f) ? g.lgt_recoil_fov : g.lgt_fov;
    const Aim t = pick_target(c, clampf(fov, 1.f, 180.f));
    if (!t.valid) { handle_no_target(c); return; }

    s.lost          = false;
    g_dbg_target    = t.key.idx;
    g_dbg_hitbox    = t.key.hb;
    g_dbg_aim_pitch = t.hit.p;
    g_dbg_aim_yaw   = t.hit.y;

    if (t.key.idx != s.target) start_target(c, t);

    const bool scope_wait = autoscope_waiting(c);
    const bool user_fire  = (*c.buttons & IN_ATTACK) || s_fire.held || c.shot.loose;
    const bool snap       = s.silent && user_fire;       // tepki süresi de beklenmez
    if (scope_wait || (!snap && s.phase == Phase::React && before(c.now, s.react_until))) {
        if (!scope_wait) let_go(c);
        s.phase   = Phase::React;
        s.vel     = Ang{};
        s.prev_ok = false;
        // PSilent'te önceki hedeften yeni hedefe geçiliyorsa açı yerinde
        // bekler; kullanıcının açısına bir anlık dönüş sıçrama olurdu.
        if (s.silent && mag(sub(s.sent, c.ref)) > SETTLE_DEG && s_have_last_cmd &&
            mag(sub(s_last_cmd, c.raw)) > SETTLE_DEG) {
            write_aim(c);
        } else {
            s.sent = c.ref;
            leave_cmd(c);
        }
        return;
    }
    if (!s.silent && s.phase != Phase::Track) start_visible(c);
    s.phase = Phase::Track;

    const bool firing = user_fire || g.lgt_autoshoot;
    const float smooth = clampf(recoil_on ? g.lgt_recoil_smooth
                              : firing    ? g.lgt_smooth_fire
                                          : g.lgt_smooth, 1.f, 30.f);
    step_towards(c, t, smooth, snap);
    c.shoot    = c.shot.loose || ((c.shot.possible || !c.shot.known) && (user_fire || autoshoot_due(c)));
    c.bend_yaw = c.shoot ? atan2f(c.shot.side, t.dist) * R2D : 0.f;
    decide_fire(c, t);
    if (!(*c.buttons & IN_ATTACK) && !c.shot.loose) c.shoot = false;  // mermi çıkmayacak
    write_aim(c);
}

void reset() {
    release();
    if (s_carry.left > 0.f) {
        const Ang a = norm({ s_carry.view[0] + s_carry.comp.p,
                             s_carry.view[1] + s_carry.comp.y });
        s_carry.view[0] = a.p;
        s_carry.view[1] = a.y;
    }
    s_carry         = Carry{};
    s_mouse         = Mouse{};
    s_recoil        = Recoil{};
    s_fire          = Fire{};
    s_scope         = Scope{};
    s_have_last_cmd = false;
    s_pin_ok        = false;
    s_qpc_last      = 0;
    bullet::reset();

    g_dbg_target     = -1;
    g_dbg_hitbox     = -1;
    g_dbg_ac_blocked = false;
    g_dbg_dt         = 0.f;
    g_dbg_factor     = 0.f;
}

} // namespace features::legitbot
