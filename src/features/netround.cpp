#include "netround.h"

#include <algorithm>
#include <cmath>

namespace features::netround {
namespace {

constexpr int   SLOTS     = 128;          // motor en çok 63 komut bekletir
constexpr float Q_ORIGIN  = 1.f / 128.f;  // delta.lst: clientdata_t
constexpr float Q_VEL     = 1.f / 8.f;
constexpr float Q_STAMINA = 1.f;
constexpr float FAR_Q     = 3.f;          // bu kadar adımdan uzaksa tahmin tutmamıştır

constexpr float SNAP      = 2.f;          // PM: ayağın bu kadar altında zemin varsa yere oturtur
constexpr float SNAP_GAP  = 0.03125f;     // PM: zeminle bırakılan aralık
constexpr float SURE_GAP  = 0.01f;

struct Entry {
    int      seq = -1;
    unsigned t   = 0;                     // komutların toplam süresi (ms)
    State    s;
};

// Sunucunun düşey hızından yerçekimi. Pencere uzadıkça olası aralık daralır.
struct Fall {
    bool     on = false;
    unsigned t0 = 0;
    float    v_lo = 0.f, v_hi = 0.f;      // başlangıç hızı
    float    g_lo = 0.f, g_hi = 0.f;      // birim/sn²
};

struct Memory {
    Entry    ring[SLOTS];
    unsigned t = 0;
    int      last_seq = -1;
    Fall     fall;
    int      good = 0, off = 0;           // düşeyde üst üste tutan / tutmayan paket
    float    accel   = 0.f;               // tahminde kullanılan düşüş ivmesi
    float    sent    = 0.f;               // sunucunun bildirdiği çarpan
    float    learned = 0.f;               // görülerek bulunan çarpan (0: yok)
};
Memory g_mem;

const Entry* find(const Memory& m, int seq)
{
    const Entry& e = m.ring[seq & (SLOTS - 1)];
    return e.seq == seq ? &e : nullptr;
}

// Sıfıra doğru q adımıyla yuvarlanmış r'nin gerçekte bulunabileceği aralık.
void bounds(float r, float q, float& lo, float& hi)
{
    lo = r > 0.f ? r : r - q;
    hi = r < 0.f ? r : r + q;
}

float restore(float own, float r, float q, bool moving)
{
    // Adımın katı değilse sunucu "değişmedi" demiştir: delta tabanında duran değer
    // daha önce geri açtığımız değerdir.
    if (r != std::round(r / q) * q) return r;
    float lo, hi;
    bounds(r, q, lo, hi);
    if (own >= lo && own <= hi) return own;
    if (std::fabs(own - r) > FAR_Q * q) return moving ? 0.5f * (lo + hi) : r;
    return own < lo ? lo : hi;
}

// Aralıktaki en yuvarlak çarpan: eklentiler 0.8, 0.64, 0.625 gibi değerler verir.
float pick(float lo, float hi)
{
    for (float step : { 0.05f, 0.01f, 0.005f, 0.001f }) {
        const float g = std::round(0.5f * (lo + hi) / step) * step;
        if (g >= lo && g <= hi) return g;
    }
    return 0.5f * (lo + hi);
}

// Havada düşey hızı yalnız yerçekimi değiştirir. Bildirilen çarpan yuvarlaktır
// (0.8 -> 0.78125), bazen hiç bildirilmez. Tahmin tutuyorsa (rampa) karışılmaz.
void learn_gravity(Memory& m, const Entry& e, const State& r, float sv_gravity)
{
    if (!r.free_fall || !e.s.free_fall) { m.fall.on = false; m.off = 0; return; }

    float lo, hi;
    bounds(r.velocity[2], Q_VEL, lo, hi);
    const float own = e.s.velocity[2];
    m.off = (own < lo - 0.02f || own > hi + 0.02f) ? m.off + 1 : 0;

    Fall& f = m.fall;
    if (f.on && e.t != f.t0) {
        const float dt = static_cast<float>(e.t - f.t0) * 0.001f;
        f.g_lo = (std::max)(f.g_lo, (f.v_lo - hi) / dt);
        f.g_hi = (std::min)(f.g_hi, (f.v_hi - lo) / dt);
        if (f.g_lo > f.g_hi) f.on = false;      // başka bir etki var: baştan
    }
    if (!f.on) { f = Fall{ true, e.t, lo, hi, 0.f, 1e4f }; return; }

    if (m.off >= 3 && (m.accel < f.g_lo || m.accel > f.g_hi))
        m.learned = (std::max)(0.001f, pick(f.g_lo / sv_gravity, f.g_hi / sv_gravity));
}

} // namespace

void reset() { g_mem = Memory{}; }

void remember(int seq, int msec, const State* predicted)
{
    Memory& m = g_mem;
    if (seq != m.last_seq) {
        if (seq != m.last_seq + 1) m.fall.on = false;   // aradaki süre bilinmiyor
        m.t += static_cast<unsigned>(msec);
        m.last_seq = seq;
    }
    Entry& e = m.ring[seq & (SLOTS - 1)];
    e.seq = predicted ? seq : -1;
    if (predicted) { e.t = m.t; e.s = *predicted; }
}

float refine(int seq, State& r, float gravity, float sv_gravity)
{
    Memory& m = g_mem;
    if (gravity != m.sent) { m.sent = gravity; m.learned = 0.f; m.fall.on = false; }
    const float told = gravity != 0.f ? gravity : 1.f;          // PM de 0'ı 1 sayar
    m.accel = (m.learned != 0.f ? m.learned : told) * sv_gravity;

    if (const Entry* e = find(m, seq)) {
        if (sv_gravity > 0.f) learn_gravity(m, *e, r, sv_gravity);

        float zl, zh, vl, vh;
        bounds(r.origin[2],   Q_ORIGIN, zl, zh);
        bounds(r.velocity[2], Q_VEL,    vl, vh);
        const float z = e->s.origin[2], v = e->s.velocity[2];
        const bool held = z > zl - 0.002f && z < zh + 0.002f && v > vl - 0.02f && v < vh + 0.02f;
        m.good = held ? m.good + 1 : 0;

        for (int k = 0; k < 3; ++k) {
            r.origin[k]   = restore(e->s.origin[k],   r.origin[k],   Q_ORIGIN, r.free_fall);
            r.velocity[k] = restore(e->s.velocity[k], r.velocity[k], Q_VEL,    r.free_fall);
        }
        r.stamina = restore(e->s.stamina, r.stamina, Q_STAMINA, r.free_fall);
    } else {
        m.good = 0;
    }
    return m.learned != 0.f ? m.learned : gravity;
}

bool sure_landing(int seq)
{
    const Memory& m = g_mem;
    const Entry* now  = find(m, seq);
    const Entry* prev = find(m, seq - 1);
    if (m.good < 3 || !now || !prev) return false;
    if (prev->s.on_ground)  return true;
    if (!prev->s.free_fall) return false;

    // Oyuncu eşiği ne kadar geçerek yere oturdu? Kıl payı geçtiyse sunucu bir komut
    // sonra değebilir; fazla geçtiyse düşerek değil, yandaki bir basamağa değmiştir.
    const float dt   = static_cast<float>(now->t - prev->t) * 0.001f;
    const float drop = (0.5f * m.accel * dt - prev->s.velocity[2]) * dt;
    const float gap  = now->s.origin[2] - SNAP_GAP + SNAP - (prev->s.origin[2] - drop);
    return gap > SURE_GAP && gap < drop + SURE_GAP;
}

} // namespace features::netround
