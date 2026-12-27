#include "autostrafe.h"

#include <algorithm>
#include <cmath>

namespace features::autostrafe {
namespace {

constexpr float R2D = 57.2957795f;
constexpr float D2R = 0.01745329252f;

constexpr float AIR_CAP     = 30.f;    // PM_AirAccelerate'in yönlü hız sınırı
constexpr float DUCK_MUL    = 0.333f;  // PM_Duck çarpanı
constexpr float MIN_SPEED   = 40.f;    // altında oyuncunun tuşu zaten hızlandırır
constexpr float VEL_ERR     = 0.2f;    // sunucu hızı 1/8 birimle gönderir
constexpr float YAW_ERR     = 1.2e-4f; // açı 16 bit gider (radyan)
// Gidişin tersini gösteren tuş bilerek frendir; ona dokunulmaz. Strafe tuşu hızlı
// dönüşte bir an geriye bakabilir, onun payı daha dardır.
constexpr float BRAKE_FWD   = -0.8f;   // W/S: ±37°
constexpr float BRAKE_SIDE  = -0.94f;  // A/D: ±20°
constexpr float ALONG       = 0.85f;   // gidişin yönünü (±32°) gösteren tuş havada işe yaramaz
constexpr float MAX_LAG     = 60.f;    // gerçek yön oyuncununkinden en çok bu kadar geride kalır
constexpr float SHOVE       = 3.f;     // bir karede bundan büyük açıklanamayan hız: dış itme
constexpr float BRAKE       = 12.f;    // sınır aşılınca bir karede bırakılan hız
constexpr float BRAKE_ZONE  = 15.f;    // sınırın bundan fazlası aşıldıysa (silah değişti) frenlenmez
constexpr float LIMIT_ZONE  = 18.f;    // sınıra bu kadar kala hız artışı en aza iner

// PM_Jump: zıplarken hız 1.2*maxspeed'i aşarsa 0.96'ya iner. İstemci bunu kendi
// tahmininde hep yapar; bazı sunucular yapmaz.
constexpr float BUNNY_MAX   = 1.2f;
constexpr float BUNNY_CUT   = 0.96f;
constexpr float LEARN_TIME  = 0.35f;   // en yüksek gecikme bundan kısa olmalı
constexpr float LEARN_ERR   = 20.f;    // iki sonuç en az 60 birim ayrıktır

float wrap(float deg)
{
    deg = std::fmod(deg, 360.f);
    if (deg > 180.f)  deg -= 360.f;
    if (deg < -180.f) deg += 360.f;
    return deg;
}

struct Air {
    float vx = 0.f, vy = 0.f, v = 0.f;
    float heading = 0.f;              // derece
    float yaw = 0.f, cy = 1.f, sy = 0.f;
    float k = 0.f;                    // friction * airaccel * dt
    float maxspeed = 250.f, duck = 1.f;
    float err = VEL_ERR;              // sunucudaki hıza göre olası sapma
};

struct Push {
    float fwd = 0.f, side = 0.f;
    float along = 0.f;                // itiş yönündeki mevcut hız
    float dx = 0.f, dy = 0.f;         // eklenecek hız
    float lateral = 0.f;              // hıza dik bileşen (+ sol)
    float gain = 0.f;                 // beklenen hız artışı
    float worst = -1.f;               // hız tahmini kayıksa en kötü artış
    bool  ok = false;
};

// PM_AirMove + PM_AirAccelerate'in tek komutluk sonucu.
Push simulate(const Air& a, float fwd, float side)
{
    Push p;
    p.fwd = fwd; p.side = side;
    const float mag = std::sqrt(fwd * fwd + side * side);
    if (mag < 1.f) return p;

    const float wx = (fwd * a.cy + side * a.sy) / mag;
    const float wy = (fwd * a.sy - side * a.cy) / mag;
    const float wish = (std::min)(mag, a.maxspeed) * a.duck;
    const float cap  = (std::min)(wish, AIR_CAP);
    const float full = a.k * wish;

    p.along = a.vx * wx + a.vy * wy;
    auto added = [&](float along) { return (std::max)(0.f, (std::min)(full, cap - along)); };
    auto gained = [&](float along) {
        const float d = added(along);
        return d * (2.f * along + d) / (2.f * a.v);
    };
    const float add = added(p.along);
    p.dx = add * wx; p.dy = add * wy;
    p.lateral = (a.vx * p.dy - a.vy * p.dx) / a.v;
    p.gain    = gained(p.along);
    p.worst   = (std::min)(gained(p.along - a.err), gained(p.along + a.err));
    p.ok      = true;
    return p;
}

// Oyuncunun iki tuş ekseninin gidişle yaptığı açının kosinüsü (basılı değilse 0).
struct Keys { float fwd = 0.f, side = 0.f; };

Keys keys_along(const Air& a, float yaw, float fwd, float side)
{
    const float c = std::cos((a.heading - yaw) * D2R), s = std::sin((a.heading - yaw) * D2R);
    Keys k;
    if (fwd  != 0.f) k.fwd  = fwd  > 0.f ?  c : -c;
    if (side != 0.f) k.side = side > 0.f ? -s :  s;
    return k;
}

// Ondalık yuvarlamanın yutamayacağı en küçük artış.
float min_gain(float v) { return 4e-4f + v * 5e-7f; }

// Hıza `along` kadar izdüşen, `sign` yanına bakan yönün bakışa göre bileşenleri.
void wish_dir(const Air& a, float along, float sign, float& f, float& s)
{
    const float c   = (std::max)(-1.f, (std::min)(1.f, along / a.v));
    const float rel = (a.heading - a.yaw) * D2R + sign * std::acos(c);
    f = std::cos(rel);
    s = -std::sin(rel);
}

// Kusursuz bir strafe'in yaptığı itiş: istenen dönüşü en yüksek kazançla verir.
// Hareket değerleri sunucuya tam sayı gider; en az açı hatalı çift seçilir.
Push full_push(const Air& a, float need)
{
    const float sign = need < 0.f ? -1.f : 1.f;
    const float wish = a.maxspeed * a.duck;
    const float cap  = (std::min)(wish, AIR_CAP);
    const float u    = (std::min)({ std::fabs(need), a.k * wish, cap });
    const float want = cap - u;
    float f, s;
    wish_dir(a, want, sign, f, s);

    Push best;
    float err = 1e9f;
    for (int m = 400; m >= 330; --m) {
        const Push p = simulate(a, std::round(m * f), std::round(m * s));
        const float e = std::fabs(p.along - want);
        if (p.ok && e < err) { err = e; best = p; }
    }
    return best;
}

// Hızı ancak belli olacak kadar artıran küçük itiş.
Push soft_push(const Air& a, float need, bool lean)
{
    const float sign = need < 0.f ? -1.f : 1.f;
    const float u    = std::fabs(need);
    const float unit = a.k * a.duck;
    const int   m0   = static_cast<int>((std::max)(6.f, (std::min)(376.f, unit > 0.f ? u / unit : 376.f)));
    const float floor_gain = min_gain(a.v);
    const float reach = (std::min)(u, a.k * a.maxspeed * a.duck);

    Push best;
    float cost = 1e9f;
    auto search = [&](float along, int from, int to) {
        float f, s;
        wish_dir(a, along, sign, f, s);
        for (int m = from; m < to; ++m) {
            const float bf = std::floor(m * f), bs = std::floor(m * s);
            for (int c = 0; c < 4; ++c) {
                const Push p = simulate(a, bf + (c & 1), bs + (c >> 1));
                if (!p.ok || p.worst < floor_gain) continue;
                const float e = std::fabs(p.lateral * sign - u) + 20.f * p.gain;
                if (e < cost) { cost = e; best = p; }
            }
        }
    };
    if (lean && reach > 2.f) search(-0.45f * reach, m0, m0 + 24);
    for (float along : { 0.6f, 1.6f, 4.f }) search(along, m0, m0 + 24);
    // Hız yükseldikçe uygun açı daralır; küçük tam sayılar onu tutturamaz.
    if (!best.ok) for (float along : { 4.f, 10.f, 18.f }) search(along, m0 + 8, m0 + 72);
    return best;
}

// Hız sınırın üstüne taştığında tek karelik küçük fren.
Push brake_push(const Air& a, float amount)
{
    const float unit = a.k * a.duck;
    const float m    = (std::max)(4.f, (std::min)(400.f, unit > 0.f ? amount / unit : 400.f));
    float f, s;
    wish_dir(a, -a.v, 1.f, f, s);
    return simulate(a, std::round(m * f), std::round(m * s));
}

struct Memory {
    bool  run = false;
    // yardımsız olsaydı oyuncunun hızı (bu basışın başından beri)
    bool  own_ok = false;
    float own[2] = {}, own_key[2] = {};
    // motorun henüz işlemediği komut
    bool  have = false;
    float raw[2] = {}, next[2] = {};
    // yüzeye değme
    bool  fall_ok = false, touching = false;
    float fall_vz = 0.f, fall_t = 0.f, shove[2] = {};
    // sunucu zıplamada hızı kesiyor mu
    uint64_t server = 0;
    enum class Bunny { Unknown, Cut, Free } bunny = Bunny::Unknown;
    bool  learn = false;
    int   seen_whole = 0;
    float learn_v = 0.f, learn_gain = 0.f, learn_t = 0.f;
};
Memory g_mem;

void land(Memory& m)
{
    m.run = m.own_ok = m.have = m.fall_ok = m.touching = m.learn = false;
}

// Rampada düşey hız yerçekimini izlemez ve yüzey yana da iter. Orada oyuncunun
// tuşu yüzeye tutunmak içindir; karışılmaz. Yalnız düşey sapma yetmez: bazı
// sunucularda oyuncunun yerçekimi istemciye bildirilenden farklıdır.
void track_fall(Memory& m, const State& st, float dt, float sx, float sy)
{
    if (!m.fall_ok) {
        m.fall_ok = true; m.fall_vz = st.vel[2]; m.fall_t = 0.f; m.shove[0] = m.shove[1] = 0.f;
        return;
    }
    m.fall_t += dt;
    m.shove[0] += sx; m.shove[1] += sy;
    if (m.fall_t < 0.03f) return;
    const float expect = st.gravity * m.fall_t;
    m.touching = std::fabs((m.fall_vz - st.vel[2]) - expect) > 0.25f * expect + 1.f &&
                 std::hypot(m.shove[0], m.shove[1]) > 0.15f * expect;
    m.fall_vz  = st.vel[2];
    m.fall_t   = m.shove[0] = m.shove[1] = 0.f;
}

// Hız sınırın üstündeyken zıplandıktan sonra sunucudan gelen hıza bakar.
void learn_cut(Memory& m, float v, float maxspeed, float dt)
{
    if (!m.learn) return;
    m.learn_t += dt;
    const bool whole = std::fabs(v - (m.learn_v + m.learn_gain)) < LEARN_ERR;
    const bool cut   = std::fabs(v - (maxspeed * BUNNY_CUT + m.learn_gain)) < LEARN_ERR;
    if (m.bunny == Memory::Bunny::Free) {
        // Tahmin artık kesmiyor; kesik hız ancak sunucudan gelmiş olabilir.
        if (m.learn_t >= LEARN_TIME) { m.learn = false; if (cut) m.bunny = Memory::Bunny::Cut; }
        return;
    }
    // Tahmin hep keser; tam hız ancak sunucudan gelmiş olabilir.
    m.seen_whole = whole ? m.seen_whole + 1 : 0;
    if (m.seen_whole >= 3)                        { m.learn = false; m.bunny = Memory::Bunny::Free; }
    else if (m.learn_t >= LEARN_TIME && cut)      m.bunny = Memory::Bunny::Cut;
}

} // namespace

void reset()
{
    Memory m;
    m.server = g_mem.server;
    m.bunny  = g_mem.bunny;
    g_mem = m;
}

bool server_keeps_speed() { return g_mem.bunny == Memory::Bunny::Free; }

void tick(const State& st, float dt, bool jump_held, bool jump_now, bool assist, const Cmd& cmd)
{
    Memory& m = g_mem;
    if (st.server != m.server) { m = Memory{}; m.server = st.server; }

    // Motor komutu tam milisaniyeyle işler, artanı sonraki komuta ekler. Bu komut
    // en az `step` sürer; fazlası itişi yalnız büyütür, kazancı eksiye çevirmez.
    const float step = (std::max)(1.f, std::floor(dt * 1000.f + 1e-3f)) * 0.001f;

    const bool takeoff = st.on_ground && jump_now;
    if (!st.walking || (st.on_ground && !takeoff)) { land(m); return; }
    if (takeoff) land(m);
    if (jump_held || takeoff) m.run = true;
    if (!m.run || dt <= 0.f || st.maxspeed < 2.f) return;

    float vx = st.vel[0], vy = st.vel[1];
    if (m.have) {
        if (vx == m.raw[0] && vy == m.raw[1]) {
            // Motor son komutu henüz işlemedi: hız bir komut geride.
            vx = m.next[0]; vy = m.next[1];
        } else {
            const float sx = vx - m.next[0], sy = vy - m.next[1];
            track_fall(m, st, dt, sx, sy);
            learn_cut(m, std::hypot(vx, vy), st.maxspeed, dt);
            if (std::hypot(sx, sy) > SHOVE) m.own_ok = false;
        }
    }
    m.raw[0] = st.vel[0]; m.raw[1] = st.vel[1];

    if (takeoff) {
        const float speed = std::hypot(vx, vy);
        const float max   = st.maxspeed * BUNNY_MAX;
        if (speed > max + 2.f) {
            m.learn = true; m.seen_whole = 0;
            m.learn_v = speed; m.learn_gain = m.learn_t = 0.f;
        }
        if (speed > max && m.bunny != Memory::Bunny::Free) {
            const float s = st.maxspeed * BUNNY_CUT / speed;
            vx *= s; vy *= s;
        }
    }

    Air a;
    a.vx = vx; a.vy = vy;
    a.v  = std::hypot(vx, vy);
    a.err = VEL_ERR + a.v * YAW_ERR;
    a.yaw = cmd.yaw + st.punch_yaw;
    a.cy = std::cos(a.yaw * D2R); a.sy = std::sin(a.yaw * D2R);
    a.heading = std::atan2(a.vy, a.vx) * R2D;
    a.k  = st.friction * st.airaccel * step;
    a.maxspeed = st.maxspeed;
    a.duck = st.ducked ? DUCK_MUL : 1.f;

    // Uygulanan itişin sonucunu bir sonraki komut için sakla.
    auto commit = [&](const Push& p) {
        m.next[0] = a.vx + p.dx; m.next[1] = a.vy + p.dy; m.have = true;
        m.learn_gain += p.gain;
    };

    // Hareket değerleri sunucuya tam sayı gider.
    const Push user = simulate(a, std::trunc(*cmd.forward), std::trunc(*cmd.side));
    const float view = cmd.view_yaw + st.punch_yaw;
    const Keys  keys = keys_along(a, view, cmd.key_fwd, cmd.key_side);
    if (!assist || a.v < MIN_SPEED || m.touching || a.k <= 0.f ||
        keys.fwd < BRAKE_FWD || keys.side < BRAKE_SIDE) {
        m.own_ok = false;
        commit(user);
        return;
    }

    // Gidiş yönünü oyuncunun kendi tuşu belirler. `own`, komutları olduğu gibi
    // gitseydi bu basışta varacağı hızdır; yönü izlenir, yalnız hız kaybı silinir.
    // Gerçek yön geride kalsa da dönüş iki kez sayılmasın diye kendi durumundan
    // ilerletilir.
    if (!m.own_ok || cmd.key_fwd != m.own_key[0] || cmd.key_side != m.own_key[1]) {
        m.own_ok = true;
        m.own[0] = a.vx; m.own[1] = a.vy;
        m.own_key[0] = cmd.key_fwd; m.own_key[1] = cmd.key_side;
    }
    Air h = a;
    h.vx = m.own[0]; h.vy = m.own[1];
    h.v  = (std::max)(1.f, std::hypot(h.vx, h.vy));
    h.heading = std::atan2(h.vy, h.vx) * R2D;
    Push turn = simulate(h, user.fwd, user.side);
    // Gidiş yönünde basılı kalan tuş (W) yandaki tuşu boşa çıkarmasın.
    if (cmd.key_fwd != 0.f && cmd.key_side != 0.f && turn.dx == 0.f && turn.dy == 0.f) {
        const Keys along = keys_along(h, view, cmd.key_fwd, cmd.key_side);
        h.yaw = view; h.cy = std::cos(view * D2R); h.sy = std::sin(view * D2R);
        if      (along.fwd  > ALONG) turn = simulate(h, 0.f, cmd.key_side);
        else if (along.side > ALONG) turn = simulate(h, cmd.key_fwd, 0.f);
    }
    m.own[0] += turn.dx; m.own[1] += turn.dy;
    float lag = wrap(std::atan2(m.own[1], m.own[0]) * R2D - a.heading);
    if (std::fabs(lag) > MAX_LAG) {
        lag = lag < 0.f ? -MAX_LAG : MAX_LAG;
        const float dir = (a.heading + lag) * D2R, v = std::hypot(m.own[0], m.own[1]);
        m.own[0] = v * std::cos(dir); m.own[1] = v * std::sin(dir);
    }

    const float limit   = st.maxspeed * BUNNY_MAX - 1.5f;
    // Zıplama tuşu bırakıldıysa bu son zıplayıştır (longjump): sınır aranmaz.
    const bool  limited = m.bunny == Memory::Bunny::Cut && jump_held && a.v > limit - LIMIT_ZONE;

    // Tuş zaten bu karede hız kazandırıyor: dokunma.
    if (!limited && user.worst > min_gain(a.v)) { commit(user); return; }

    const float reach = a.k * a.maxspeed * a.duck;
    float need = lag * D2R * a.v;
    need = (std::max)(-3.f * reach - 1.f, (std::min)(3.f * reach + 1.f, need));
    if (std::fabs(need) < 0.02f) need = turn.lateral < 0.f ? -0.02f : 0.02f;

    Push p;
    if (limited && a.v > limit && a.v < limit + BRAKE_ZONE) p = brake_push(a, BRAKE);
    else                                                    p = soft_push(a, need, limited);
    if (!p.ok) {
        const float least = 2.f * a.err + 0.1f;
        p = full_push(a, need < 0.f ? (std::min)(need, -least) : (std::max)(need, least));
    }
    if (p.ok) { *cmd.forward = p.fwd; *cmd.side = p.side; commit(p); }
    else      commit(user);
}

} // namespace features::autostrafe
