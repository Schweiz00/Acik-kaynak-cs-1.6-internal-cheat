#include "bullet.h"
#include "../sdk/shared_random.h"

#include <cmath>
#include <cstring>

namespace features::bullet {
namespace {

constexpr uint16_t IN_ATTACK = 1 << 0, IN_JUMP = 1 << 1, IN_DUCK = 1 << 2, IN_ATTACK2 = 1 << 11;
constexpr int FL_ONGROUND = 1 << 9, FL_DUCKING = 1 << 14;

constexpr int MOVETYPE_TOSS = 6;           // ölen oyuncu

// local_state_t: entity_state_t başta, clientdata_t 0x154'te, weapon_data_t
// dizisi 0x330'da
constexpr int PS_MOVETYPE = 0x58,
              CL_ORIGIN = 0x154, CL_VELOCITY = 0x160, CL_PUNCH = 0x170, CL_FLAGS = 0x17C,
              CL_VIEW_Z = 0x190, CL_HEALTH = 0x194, CL_IN_DUCK = 0x198, CL_FOV = 0x1B4,
              CL_WEAPON = 0x1BC, CL_NEXT_ATTACK = 0x1D0, CL_IUSER3 = 0x2E8,
              WEAPONS = 0x330, WEAPON_SIZE = 88;
constexpr int WD_CLIP = 0x04, WD_NEXT_PRIMARY = 0x08, WD_NEXT_SECONDARY = 0x0C, WD_IN_RELOAD = 0x14,
              WD_LAST_FIRE = 0x28, WD_SHOTS = 0x30, WD_STATE = 0x34;
constexpr int CMD_MSEC = 2, CMD_BUTTONS = 30;

// Süreler ağda 1 ms'ye kesilir; oyun hazır silahta -0,001 gönderir.
constexpr float MS    = 0.001f;
constexpr float NOISE = 0.0001f;
constexpr float NEVER = 1.0e9f;
constexpr float JUMP_SPEED = 268.33f;      // sqrt(2 * 800 * 45)

enum class Kind : uint8_t { Rifle, Pistol, Marksman, Bolt };

struct Cone { float base, gain; };                  // genişlik = base + gain * a
struct Kick { float up, side, up_mod, side_mod, up_max, side_max; };

// Sabitler mp.dll'den okundu, mp.dll ve ReGameDLL çalıştırılarak denetlendi.
struct Weapon {
    int   id;
    Kind  kind;
    int   mask, want;                               // silah durumu: (state & mask) == want
    Cone  air, fast, moving, duck, stand;
    float fast_over, moving_over;                   // bu hızların üstünde
    float unscoped;                                 // dürbünsüz ek
    // Rifle:    a = n^pow / div + add, en çok max
    // Pistol:   a -= (div - geçen süre) * add, [min, max] içinde
    // Marksman: a = geçen süre * div + add, en çok max
    int   pow;
    float div, add, min, max;
    float deploy, reload;
    const Kick* kick;                               // havada, koşarken, çömelik, ayakta
    bool  air_first;                                // tepmede önce havada mı bakılır
};

constexpr Kick K_AK[]    = {{2.f,1.f,.5f,.35f,9.f,6.f},{1.5f,.45f,.225f,.05f,6.5f,2.5f},{.9f,.35f,.15f,.025f,5.5f,1.5f},{1.f,.375f,.175f,.0375f,5.75f,1.75f}};
constexpr Kick K_M4[]    = {{1.2f,.5f,.23f,.15f,5.5f,3.5f},{1.f,.45f,.28f,.045f,3.75f,3.f},{.6f,.3f,.2f,.0125f,3.25f,2.f},{.65f,.35f,.25f,.015f,3.5f,2.25f}};
constexpr Kick K_AUG[]   = {{1.25f,.45f,.22f,.18f,5.5f,4.f},{1.f,.45f,.275f,.05f,4.f,2.5f},{.575f,.325f,.2f,.011f,3.25f,2.f},{.625f,.375f,.25f,.0125f,3.5f,2.25f}};
constexpr Kick K_SG552[] = {{1.25f,.45f,.22f,.18f,6.f,4.f},{1.f,.45f,.28f,.04f,4.25f,2.5f},{.6f,.35f,.2f,.0125f,3.7f,2.f},{.625f,.375f,.25f,.0125f,4.f,2.25f}};
constexpr Kick K_MP5[]   = {{.9f,.475f,.35f,.0425f,5.f,3.f},{.5f,.275f,.2f,.03f,3.f,2.f},{.225f,.15f,.1f,.015f,2.f,1.f},{.25f,.175f,.125f,.02f,2.25f,1.25f}};
constexpr Kick K_TMP[]   = {{1.1f,.5f,.35f,.045f,4.5f,3.5f},{.8f,.4f,.2f,.03f,3.f,2.5f},{.7f,.35f,.125f,.025f,2.5f,2.f},{.725f,.375f,.15f,.025f,2.75f,2.25f}};
constexpr Kick K_P90[]   = {{.9f,.45f,.35f,.04f,5.25f,3.5f},{.45f,.3f,.2f,.0275f,4.f,2.25f},{.275f,.2f,.125f,.02f,3.f,1.f},{.3f,.225f,.125f,.02f,3.25f,1.25f}};
constexpr Kick K_MAC10[] = {{1.3f,.55f,.4f,.05f,4.75f,3.75f},{.9f,.45f,.25f,.035f,3.5f,2.75f},{.75f,.4f,.175f,.03f,2.75f,2.5f},{.775f,.425f,.2f,.03f,3.f,2.75f}};
constexpr Kick K_UMP[]   = {{.125f,.65f,.55f,.0475f,5.5f,4.f},{.55f,.3f,.225f,.03f,3.5f,2.5f},{.25f,.175f,.125f,.02f,2.25f,1.25f},{.275f,.2f,.15f,.0225f,2.5f,1.5f}};
constexpr Kick K_M249[]  = {{1.8f,.65f,.45f,.125f,5.f,3.5f},{1.1f,.5f,.3f,.06f,4.f,3.f},{.75f,.325f,.25f,.025f,3.5f,2.5f},{.8f,.35f,.3f,.03f,3.75f,3.f}};

constexpr Cone NONE = { 0.f, 0.f };
#define RIFLE(id, mask, want, ab, ag, fb, fg, sg, over, p, div, add, max, dep, rel, kick, first) \
    { id, Kind::Rifle, mask, want, {ab,ag}, {fb,fg}, NONE, {0.f,sg}, {0.f,sg}, over, NEVER, 0.f, p, div, add, 0.f, max, dep, rel, kick, first }
#define PISTOL(id, mask, want, a, m, d, s, span, k, min, max) \
    { id, Kind::Pistol, mask, want, {0.f,a}, NONE, {0.f,m}, {0.f,d}, {0.f,s}, NEVER, 0.f, 0.f, 0, span, k, min, max, max, max, nullptr, false }

constexpr Weapon TABLE[] = {
    RIFLE(28, 0, 0,       .04f,.4f,   .04f,.07f,    .0275f, 140.f, 3, 200.f, .35f, 1.25f, .2f, .2f, K_AK, false),      // AK-47
    RIFLE(22, 4, 0,       .035f,.4f,  .035f,.07f,   .02f,   140.f, 3, 220.f, .3f,  1.f,   .2f, .2f, K_M4, false),      // M4A1
    RIFLE(22, 4, 4,       .035f,.4f,  .035f,.07f,   .025f,  140.f, 3, 220.f, .3f,  1.f,   .2f, .2f, K_M4, false),      // M4A1 susturuculu
    RIFLE( 8, 0, 0,       .035f,.4f,  .035f,.07f,   .02f,   140.f, 3, 215.f, .3f,  1.f,   .2f, 0.f, K_AUG, false),     // AUG
    RIFLE(27, 0, 0,       .035f,.45f, .035f,.075f,  .02f,   140.f, 3, 220.f, .3f,  1.f,   .2f, .2f, K_SG552, false),   // SG552
    RIFLE(15, 16, 16,     .03f,.3f,   .03f,.07f,    .02f,   140.f, 3, 215.f, .3f,  1.f,   .2f, 0.f, K_AUG, false),     // Famas üçlü
    { 15, Kind::Rifle, 16, 0, {.04f,.3f}, {.04f,.07f}, NONE, {.01f,.02f}, {.01f,.02f}, 140.f, NEVER, 0.f,
      3, 215.f, .3f, 0.f, 1.f, .2f, 0.f, K_AUG, false },                                                               // Famas
    RIFLE(14, 0, 0,       .04f,.3f,   .04f,.07f,    .0375f, 140.f, 3, 200.f, .35f, 1.25f, .2f, .2f, K_M4, false),      // Galil
    RIFLE(20, 0, 0,       .045f,.5f,  .045f,.095f,  .03f,   140.f, 3, 175.f, .4f,  .9f,   .2f, .2f, K_M249, true),     // M249
    RIFLE(30, 0, 0,       0.f,.3f,    0.f,.115f,    .045f,  170.f, 2, 175.f, .45f, 1.f,   .2f, .2f, K_P90, true),      // P90
    RIFLE(19, 0, 0,       0.f,.2f,    0.f,0.f,      .04f,   NEVER, 2, 220.1f,.45f, .75f,  0.f, 0.f, K_MP5, true),      // MP5
    RIFLE(23, 0, 0,       0.f,.25f,   0.f,0.f,      .03f,   NEVER, 3, 200.f, .55f, 1.4f,  .2f, .2f, K_TMP, true),      // TMP
    RIFLE( 7, 0, 0,       0.f,.375f,  0.f,0.f,      .03f,   NEVER, 3, 200.f, .6f,  1.65f, .15f, 0.f, K_MAC10, true),   // MAC-10
    RIFLE(12, 0, 0,       0.f,.24f,   0.f,0.f,      .04f,   NEVER, 2, 210.f, .5f,  1.f,   0.f, 0.f, K_UMP, true),      // UMP45
    PISTOL(16, 1, 0,      1.2f, .225f, .08f,  .1f,  .3f,   .275f, .6f,   .92f),   // USP
    PISTOL(16, 1, 1,      1.3f, .25f,  .125f, .15f, .3f,   .275f, .6f,   .92f),   // USP susturuculu
    PISTOL(17, 2, 0,      1.f,  .165f, .075f, .1f,  .325f, .275f, .6f,   .9f),    // Glock
    PISTOL(17, 2, 2,      1.2f, .185f, .095f, .3f,  .325f, .275f, .6f,   .9f),    // Glock üçlü
    PISTOL(26, 0, 0,      1.5f, .25f,  .115f, .13f, .4f,   .35f,  .55f,  .9f),    // Deagle
    PISTOL( 1, 0, 0,      1.5f, .255f, .075f, .15f, .325f, .3f,   .6f,   .9f),    // P228
    PISTOL(11, 0, 0,      1.5f, .255f, .075f, .15f, .275f, .25f,  .725f, .92f),   // Five-Seven
    PISTOL(10, 0, 0,      1.3f, .175f, .08f,  .1f,  .325f, .275f, .55f,  .88f),   // Elite
    { 13, Kind::Marksman, 0, 0, {0.f,.45f}, NONE, {.15f,0.f}, {0.f,.04f}, {0.f,.05f}, NEVER, 0.f, .025f,
      0, .35f, .65f, 0.f, .98f, 0.f, 0.f, nullptr, false },                                                            // SG550
    { 24, Kind::Marksman, 0, 0, {.45f,0.f}, NONE, {.15f,0.f}, {.035f,0.f}, {.055f,0.f}, NEVER, 0.f, .025f,
      0, .3f, .55f, 0.f, .98f, .2f, .2f, nullptr, false },                                                             // G3SG1
    { 18, Kind::Bolt, 0, 0, {.85f,0.f}, {.25f,0.f}, {.1f,0.f}, {0.f,0.f}, {.001f,0.f}, 140.f, 10.f, .08f,
      0, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, nullptr, false },                                                               // AWP
    {  3, Kind::Bolt, 0, 0, {.2f,0.f}, {.075f,0.f}, NONE, {0.f,0.f}, {.007f,0.f}, 170.f, NEVER, .025f,
      0, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, nullptr, false },                                                               // Scout
};
#undef RIFLE
#undef PISTOL

constexpr int AUG = 8, ELITE = 10, FAMAS = 15, GLOCK = 17, G3SG1 = 24, SG552 = 27;
constexpr int ELITE_LEFT = 8;
constexpr float ELITE_SIDE = 5.f;

const Weapon* find(int id, int state)
{
    for (const Weapon& w : TABLE)
        if (w.id == id && (state & w.mask) == w.want) return &w;
    return nullptr;
}

// Üçlü atış kipi
bool bursts(const Weapon& w) { return w.want && (w.id == FAMAS || w.id == GLOCK); }

// Sağ tık bir işe yarar mı? Yaramayan silahta oyun tuşu yok sayar.
bool has_second(const Weapon& w) { return w.mask || w.unscoped > 0.f || w.id == AUG || w.id == SG552; }

template <class T> T at(const uint8_t* p, int off)
{
    T v;
    memcpy(&v, p + off, sizeof(T));
    return v;
}

struct Slot { int clip, shots, state; bool reloading; float next_primary, next_secondary, last_fire; };

Slot slot(const uint8_t* s, int id)
{
    const uint8_t* w = s + WEAPONS + WEAPON_SIZE * (id & 31);
    return { at<int>(w, WD_CLIP), at<int>(w, WD_SHOTS), at<int>(w, WD_STATE), at<int>(w, WD_IN_RELOAD) != 0,
             at<float>(w, WD_NEXT_PRIMARY), at<float>(w, WD_NEXT_SECONDARY), at<float>(w, WD_LAST_FIRE) };
}

struct Range { float lo = NEVER, hi = -1.f; };

// Oyuncunun duruşu. Sınırdaki komutlarda iki olasılık da işaretlenir.
struct Stance { bool air, duck, stand; float slow, quick; };   // en az ve en çok hız

// Otomatiklerin doğruluğu sunucunun oyun koduna göre iki türlü ilerler:
//   OLD: özgün mp.dll ve eski ReGameDLL. Bölme tam sayıyladır, değer silah
//        değişene kadar son atıştaki gibi kalır.
//   NEW: 5.21.0.540 (Ekim 2021) ve sonraki ReGameDLL. Bölme kesirlidir, atış
//        sayısı sıfıra inince değer başa döner.
enum { OLD, NEW, KINDS };

// Sunucudaki silahın istemciye gelmeyen ya da geç gelen durumu.
struct Gun {
    int    clip = 0, shots = 0;
    bool   firing = false;      // m_bDelayFire
    double drop_at = 0.0;       // m_flDecreaseShotsFired
    float  acc[KINDS] = {};
    float  punch[2] = {};
    float  side = 0.f;          // punch[1] içinde son atıştan kalan; işareti yönü
    float  wait_min = -1.f, wait_max = -1.f;   // sıradaki atışa kalan süre bu aralıkta
    int    zoom = 0;            // dürbün kademesi, 0 = kapalı
    int    zoom_back = 0;       // atıştan sonra yeniden açılacak kademe
    int    burst = 0;           // üçlü atıştan kalan mermi
    double burst_at = 0.0;
    Range  burst_range;
    float  burst_width = 0.f;
};

constexpr int RING = 128;

struct Track {
    int   seq = -1, id = 0;
    Gun   now;
    Gun   before;               // son atıştan önceki durum
    int   shot_seq = -RING;     // o atışın komutu
    float open = 0.f;           // sunucu o atışı bu süre içinde yapmış olmayabilir
};

struct After {                  // son tahmin edilen komuttan sonra
    int      seq = -1, flags = 0, state = 0;
    bool     in_duck = false, can_shoot = false, reloading = false;
    uint16_t buttons = 0;
    float    origin[3] = {}, vel[3] = {}, view_z = 0.f;
    float    next_secondary = 0.f, next_attack = 0.f, last_fire = 0.f;
    double   time = 0.0;
};

Track          s_ring[RING];
After          s_after;
const uint8_t* s_last_to = nullptr;
int            s_last_seq = -1;
bool           s_left[32] = {};      // silahın son bilinen yatay tepme yönü

// Yeni ReGameDLL (5.26'dan beri) ölen oyuncunun canını 0 gönderir, ötekiler
// eksi değeriyle. İlk ölüme kadar iki tür de olası sayılır.
bool s_new_server = false, s_seen_negative = false;

void learn_server(const uint8_t* s)
{
    if (at<int>(s, PS_MOVETYPE) != MOVETYPE_TOSS) return;
    const float health = at<float>(s, CL_HEALTH);
    if (health < 0.f) s_seen_negative = true;
    s_new_server = health == 0.f && !s_seen_negative;
}

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// PM_DropPunchAngle
void drop(Gun& g, float dt)
{
    const float len = sqrtf(g.punch[0] * g.punch[0] + g.punch[1] * g.punch[1]);
    if (len <= 0.f) return;
    const float left = len - (10.f + len * 0.5f) * dt;
    const float k = left > 0.f ? left / len : 0.f;
    g.punch[0] *= k; g.punch[1] *= k; g.side *= k;
}

float rifle_accuracy(const Weapon& w, int shots, bool whole)
{
    const int n = w.pow == 3 ? shots * shots * shots : shots * shots;
    // MP5'in böleni iki sunucuda da kesirli
    const float q = whole && w.div == floorf(w.div)
                  ? static_cast<float>(n / static_cast<int>(w.div)) : n / w.div;
    return clampf(q + w.add, 0.f, w.max);
}

void set_accuracy(const Weapon& w, Gun& g, int shots)
{
    g.acc[OLD] = rifle_accuracy(w, shots, true);
    g.acc[NEW] = rifle_accuracy(w, shots, false);
}

void set_all(Gun& g, float acc) { for (float& a : g.acc) a = acc; }

float speed2d(const uint8_t* s)
{
    const float x = at<float>(s, CL_VELOCITY), y = at<float>(s, CL_VELOCITY + 4);
    return sqrtf(x * x + y * y);
}

// Saçılma genişliği, sunucunun first..last türleri için
Range width(const Weapon& w, const float acc[KINDS], int first, int last, bool unscoped, const Stance& p)
{
    Range r;
    const auto add = [&](const Cone& c) {
        for (int k = first; k <= last; ++k) {
            const float a = w.kind == Kind::Rifle ? acc[k] : 1.f - acc[k];
            float v = c.base + c.gain * a;
            if (unscoped) v += w.unscoped;
            if (w.id == G3SG1) v *= a;
            if (v < r.lo) r.lo = v;
            if (v > r.hi) r.hi = v;
        }
    };
    if (p.air) { add(w.air); return r; }
    if (p.quick > w.fast_over)   add(w.fast);
    if (p.slow  > w.fast_over)   return r;
    if (p.quick > w.moving_over) add(w.moving);
    if (p.slow  > w.moving_over) return r;
    if (p.duck)  add(w.duck);
    if (p.stand) add(w.stand);
    return r;
}

Range width(const Weapon& w, const float acc[KINDS], bool unscoped, const Stance& p)
{
    return width(w, acc, s_new_server ? NEW : OLD, NEW, unscoped, p);
}

float likely_width(const Weapon& w, const float acc[KINDS], bool unscoped, bool air, bool duck, float speed)
{
    const int kind = s_new_server ? NEW : OLD;
    return width(w, acc, kind, kind, unscoped, { air, duck, !duck, speed, speed }).hi;
}

// CBasePlayerWeapon::KickBack
void kick_back(const Weapon& w, Gun& g, const uint8_t* after, bool left)
{
    if (!w.kick) {
        if (w.id != 17) g.punch[0] -= 2.f;             // Glock tepmez
        g.side = 0.f;
        return;
    }
    const int  flags = at<int>(after, CL_FLAGS);
    const bool air = !(flags & FL_ONGROUND), run = speed2d(after) > 0.f;
    const Kick& k = w.kick[(air && (w.air_first || !run)) ? 0 : run ? 1 : (flags & FL_DUCKING) ? 2 : 3];
    const float n    = static_cast<float>(g.shots);
    const float up   = g.shots == 1 ? k.up   : k.up   + n * k.up_mod;
    const float side = g.shots == 1 ? k.side : k.side + n * k.side_mod;
    g.punch[0] = clampf(g.punch[0] - up, -k.up_max, NEVER);
    const float was = g.punch[1];
    g.punch[1] = left ? clampf(was + side, -NEVER, k.side_max) : clampf(was - side, -k.side_max, NEVER);
    g.side = g.punch[1] - was;
}

// Dürbünlülerin doğruluğu son atıştan bu yana geçen süreye bağlıdır.
void rest(const Weapon& w, Gun& g, double since, bool first_ever)
{
    if (!first_ever)          set_all(g, clampf(static_cast<float>(since) * w.div + w.add, 0.f, w.max));
    else if (w.id == G3SG1)   set_all(g, w.max);
}

void fire(const Weapon& w, Gun& g, const uint8_t* after, double now, float last_fire, bool left)
{
    const bool   first_ever = last_fire == 0.f;
    const double since = now - last_fire;
    if (bursts(w)) {
        const int   flags = at<int>(after, CL_FLAGS);
        const bool  duck = (flags & FL_DUCKING) != 0, air = !(flags & FL_ONGROUND);
        const float v = speed2d(after);
        g.burst       = 2;
        g.burst_at    = w.id == GLOCK ? 0.0 : now + 0.05;
        g.burst_range = w.id == GLOCK ? Range{ 0.05f, 0.05f } : width(w, g.acc, false, { air, duck, !duck, v, v });
        g.burst_width = w.id == GLOCK ? 0.05f : likely_width(w, g.acc, false, air, duck, v);
    }
    ++g.shots;
    g.firing = true;
    if (w.kind == Kind::Rifle) {
        set_accuracy(w, g, g.shots);
    } else if (!first_ever && w.kind == Kind::Pistol) {
        for (float& a : g.acc)
            a = clampf(a - (w.div - static_cast<float>(since)) * w.add, w.min, w.max);
    } else if (w.kind == Kind::Marksman) {
        g.shots = 0;
        rest(w, g, since, first_ever);
    } else if (w.kind == Kind::Bolt && g.zoom) {
        g.zoom_back = g.zoom;
        g.zoom = 0;
    }
    kick_back(w, g, after, left);
}

// ItemPostFrame, tetik bırakılmışken
void idle(const Weapon& w, Gun& g, double now)
{
    if (g.firing) {
        g.firing = false;
        if (g.shots > 15) g.shots = 15;
        g.drop_at = now + 0.4;
    }
    if (w.kind == Kind::Pistol) {
        g.shots = 0;
    } else if (g.shots > 0 && g.drop_at < now) {
        g.drop_at = now + 0.0225;
        if (--g.shots == 0) g.acc[NEW] = w.deploy;
    }
}

int zoom_level(const uint8_t* s)
{
    const float fov = at<float>(s, CL_FOV);
    return fov >= 89.5f || fov < 1.f ? 0 : fov > 30.f ? 1 : 2;
}

// Sunucunun gönderdiği süre 1 ms'ye kesiktir; iki paketin kesişimi daha dardır.
void narrow(Gun& g, float sent)
{
    const bool  ready = sent < -MS * 0.5f;
    const float lo = ready ? -1.f : sent > 0.f ? sent : -MS;
    const float hi = ready ? -MS  : sent + MS;
    if (g.wait_min < lo) g.wait_min = lo;
    if (g.wait_max > hi) g.wait_max = hi;
    if (g.wait_min > g.wait_max + NOISE) { g.wait_min = lo; g.wait_max = hi; }
}

// Silah yeni ele alındı ya da geçmişi bilinmiyor.
void begin(Track& t, const uint8_t* s, double now)
{
    t = Track{};
    t.id = at<int>(s, CL_WEAPON);
    const Slot e = slot(s, t.id);
    Gun& g = t.now;
    g.clip = e.clip; g.shots = e.shots; g.drop_at = now + 0.4;
    g.wait_min = -1.f; g.wait_max = NEVER;
    narrow(g, e.next_primary);
    g.zoom = zoom_level(s);
    g.punch[0] = at<float>(s, CL_PUNCH); g.punch[1] = at<float>(s, CL_PUNCH + 4);
    const Weapon* w = find(t.id, e.state);
    if (!w) return;
    if (w->kind == Kind::Rifle && e.shots > 0) set_accuracy(*w, g, e.shots);
    else if (w->kind == Kind::Marksman)        set_all(g, e.last_fire > 0.f ? w->max : 0.f);
    else                                       set_all(g, e.reloading ? w->reload : w->deploy);
}

// Sunucunun gönderdiği durum esas alınır.
void correct(Track& t, const uint8_t* s, double now)
{
    const int id = at<int>(s, CL_WEAPON);
    if (id != t.id) { begin(t, s, now); return; }
    const Slot e = slot(s, id);
    const Weapon* w = find(id, e.state);

    Gun& g = t.now;
    const int more = e.clip - g.clip;
    if (more != 0) {
        const bool recent = t.seq - t.shot_seq < RING / 2;
        if (recent && more > 0 && e.clip == t.before.clip) {  // tahmin edilen mermi daha çıkmamış
            g = t.before;
            t.open = 0.f;
        } else if (w && bursts(*w) && recent && g.burst + more >= 0 && g.burst + more <= 2) {
            g.burst += more;
            if (g.burst_at > 0.0) g.burst_at = more < 0 ? now + 0.1 : now;
        } else if (more == -1 && w) {                         // sunucu bizden önce atmış
            g.shots = e.shots - (w->kind == Kind::Marksman ? 0 : 1);
            fire(*w, g, s, now, e.last_fire, s_left[id & 31]);
        } else {
            begin(t, s, now);
        }
    }
    narrow(g, e.next_primary);
    g.zoom = zoom_level(s);
    if (g.zoom) g.zoom_back = 0;
    const float py = at<float>(s, CL_PUNCH + 4);
    if (g.side != 0.f) {
        // Yön sunucuda rastgele değişir; yanlış tahmin edildiyse fark iki katıdır.
        if (fabsf(py - g.punch[1]) > fabsf(g.side)) g.side = -g.side;
        s_left[id & 31] = g.side > 0.f;
    }
    g.clip = e.clip; g.shots = e.shots;
    g.punch[0] = at<float>(s, CL_PUNCH); g.punch[1] = py;
}

void pass(Gun& g, float dt)
{
    drop(g, dt);
    g.wait_min = clampf(g.wait_min - dt, -1.f, NEVER);
    g.wait_max = clampf(g.wait_max - dt, -1.f, NEVER);
}

void step(Track& t, const uint8_t* from, const uint8_t* to, uint16_t buttons, float dt, double now)
{
    Gun& g = t.now;
    const float ready = g.wait_max;
    pass(g, dt);
    pass(t.before, dt);
    t.open -= dt;
    if (at<int>(to, CL_WEAPON) != t.id) {
        const Gun was = g;
        begin(t, to, now);
        g.punch[0] = was.punch[0]; g.punch[1] = was.punch[1];
        g.zoom = 0;
        return;
    }
    const Slot a = slot(from, t.id), b = slot(to, t.id);
    const float wait[2] = { g.wait_min, g.wait_max };
    if (fabsf(b.next_primary - clampf(a.next_primary - dt, -1.f, NEVER)) > MS * 0.4f)
        g.wait_min = g.wait_max = b.next_primary;      // silah yeni bir süre koydu

    const Weapon* w = find(t.id, a.state);
    if (!w || at<float>(from, CL_NEXT_ATTACK) > 0.f) return;

    // Üçlü atışın kalanı tetiğe bakmaz. Zamanı 2 ms oynayabilir; o süre
    // geçmeden atılmış sayılmaz.
    if (g.burst > 0 && now > g.burst_at + (g.burst_at > 0.0 ? 2 * MS : 0.0)) {
        --g.burst; --g.clip;
        if (g.burst_at > 0.0) g.burst_at += 0.1;
    }
    if (g.zoom_back && ready <= 0.f) { g.zoom = g.zoom_back; g.zoom_back = 0; }
    if (w->unscoped > 0.f && (buttons & IN_ATTACK2) && a.next_secondary <= 0.f)
        g.zoom = (g.zoom + 1) % 3;

    if (b.reloading) {
        g.shots = 0; g.firing = false; g.burst = 0;
        g.zoom = g.zoom_back = 0;
        if (w->kind == Kind::Rifle || w->kind == Kind::Pistol) set_all(g, w->reload);
    } else if (b.clip == a.clip - 1 && (buttons & IN_ATTACK)) {
        t.before = g;
        t.before.wait_min = wait[0]; t.before.wait_max = wait[1];
        t.shot_seq = t.seq + 1;
        t.open = ready > -NOISE ? ready + NOISE : 0.f;
        fire(*w, g, to, now, a.last_fire, s_left[t.id & 31]);
        g.wait_max += t.open;
        --g.clip;
    } else if (!(buttons & (IN_ATTACK | (has_second(*w) ? IN_ATTACK2 : 0)))) {
        idle(*w, g, now);
    }
    if (!bursts(*w)) g.clip = b.clip;
}

// Oyun, yanıtı gelmemiş 62 komuttan sonra yeni pakete kadar tahmin yapmaz; yüksek
// fps'te 10-20 ms'lik aralar olur. Son bilinen duruma göre silah o arada hazır mı?
bool ready_in_gap(const Track& t, const Weapon& w, int seq, float dt)
{
    const After& a = s_after;
    const float passed = (seq - 1 - a.seq) * dt;
    return a.can_shoot && !a.reloading && t.now.clip > 0 &&
           (w.kind != Kind::Pistol || t.now.shots == 0) &&
           t.now.wait_min - passed < MS && a.next_attack - passed < MS;
}

} // namespace

void note(const uint8_t* from, const uint8_t* to, const uint8_t* cmd, double time, int seq, bool first)
{
    if (!from || !to || !cmd || seq < 0) return;
    const float    dt      = cmd[CMD_MSEC] * 0.001f;
    const uint16_t buttons = at<uint16_t>(cmd, CMD_BUTTONS);

    if (first) learn_server(from);

    // 50 ms'den uzun komutu oyun ikiye bölüp aynı numarayla iki kez yürütür.
    const bool second_half = seq == s_last_seq && from == s_last_to;
    Track& out = s_ring[seq % RING];
    Track  t   = second_half ? out : s_ring[(seq + RING - 1) % RING];
    if (t.seq != (second_half ? seq : seq - 1)) begin(t, from, time);
    else if (first && !second_half)             correct(t, from, time);
    step(t, from, to, buttons, dt, time);
    t.seq = seq;
    out   = t;
    s_last_to = to; s_last_seq = seq;

    After& a = s_after;
    const Slot e = slot(to, t.id);
    memcpy(a.origin, to + CL_ORIGIN,   sizeof(a.origin));
    memcpy(a.vel,    to + CL_VELOCITY, sizeof(a.vel));
    a.seq = seq; a.buttons = buttons;
    a.flags = at<int>(to, CL_FLAGS);      a.in_duck = at<int>(to, CL_IN_DUCK) != 0;
    a.view_z = at<float>(to, CL_VIEW_Z);  a.next_attack = at<float>(to, CL_NEXT_ATTACK);
    a.next_secondary = e.next_secondary;  a.last_fire = e.last_fire;
    a.state = e.state;                    a.reloading = e.reloading;
    a.time = time + dt;
    a.can_shoot = (at<int>(to, CL_IUSER3) & 1) != 0;
}

bool punch_for(int seq, float dt, float out[2])
{
    const Track& t = s_ring[(seq + RING - 1) % RING];
    if (seq < 1 || t.seq != seq - 1) return false;
    Gun g = t.open > 0.f ? t.before : t.now;
    drop(g, dt);
    out[0] = g.punch[0]; out[1] = g.punch[1];
    return true;
}

Shot next(int seq, float dt, uint16_t buttons, bool moving)
{
    Shot r;
    const After& a = s_after;
    if (a.seq < 0 || a.seq >= seq || seq - a.seq > RING / 2) return r;

    // Sunucu, bu komutun hareketinden sonraki duruma bakar.
    const bool ground = (a.flags & FL_ONGROUND) != 0;
    const bool jump   = ground && (buttons & IN_JUMP) && !(a.buttons & IN_JUMP);
    if (a.seq == seq - 1) {
        r.eye_ok = true;
        for (int k = 0; k < 3; ++k) r.eye[k] = a.origin[k] + a.vel[k] * dt;
        r.eye[2] += a.view_z + (jump ? JUMP_SPEED * dt : 0.f);
    }

    const Track& t = s_ring[a.seq % RING];
    const Weapon* w = t.seq == a.seq ? find(t.id, a.state) : nullptr;
    if (!w) return r;
    r.semi = w->kind == Kind::Pistol;
    if (a.seq != seq - 1) { r.soon = ready_in_gap(t, *w, seq, dt); return r; }
    if (!punch_for(seq, dt, r.punch)) return r;

    // Sunucu son atışı daha yapmamış olabilir: o zaman bu komutta yapar.
    const bool late = t.open > 0.f;
    const Gun& g    = late ? t.before : t.now;
    const bool zoom = g.zoom || (g.zoom_back && g.wait_max <= 0.f);
    const bool rest_of_burst = t.now.burst > 0 && a.next_attack <= 0.f &&
                               a.time > t.now.burst_at - 2 * MS;
    const bool second = (buttons & IN_ATTACK2) && a.next_secondary <= MS && has_second(*w);
    const bool loaded = a.can_shoot && !a.reloading && !second && g.clip > 0 &&
                        (w->kind != Kind::Pistol || g.shots == 0);
    r.known    = true;
    r.loose    = rest_of_burst || (late && loaded);
    r.possible = loaded && !r.loose && g.wait_min < MS + NOISE && a.next_attack < MS + NOISE;
    r.sure     = r.possible && g.wait_max <= -NOISE && a.next_attack < -MS + NOISE;

    sdk::shared_random::spread_for_seed(static_cast<uint32_t>(seq), r.x, r.y);
    if (t.id == ELITE) r.side = (a.state & ELITE_LEFT) ? -ELITE_SIDE : ELITE_SIDE;

    if (rest_of_burst) {
        r.lo = t.now.burst_range.lo; r.hi = t.now.burst_range.hi; r.width = t.now.burst_width;
        return r;
    }

    Gun n = g;
    if (w->id == G3SG1) rest(*w, n, a.time - a.last_fire, a.last_fire == 0.f);   // yeni değeri kullanır
    const float v = sqrtf(a.vel[0] * a.vel[0] + a.vel[1] * a.vel[1]);
    const float change = 1300.f * dt + 1.f;            // bir komutta en çok hız değişimi
    const bool  duck = (a.flags & FL_DUCKING) != 0, air = !ground || jump;
    const bool  unscoped = w->unscoped > 0.f && !zoom;
    const Range q = width(*w, n.acc, unscoped,
                          { air, duck || a.in_duck, !duck || !(buttons & IN_DUCK),
                            v > change ? v - change : 0.f, v > 0.f || moving ? v + change : 0.f });
    r.lo = q.lo; r.hi = q.hi;
    r.width = likely_width(*w, n.acc, unscoped, air, duck, v);
    return r;
}

void reset()
{
    for (Track& t : s_ring) t = Track{};
    s_after = After{};
    s_last_to = nullptr;
    s_last_seq = -1;
}

void forget_server() { s_new_server = s_seen_negative = false; }

} // namespace features::bullet
