#include "footsteps.h"
#include "cheats.h"
#include "../sdk/offsets.h"
#include "../sdk/playerinfo.h"
#include "../sdk/entity_life.h"

#include <windows.h>
#include <cmath>
#include <cstring>

namespace features::footsteps {

static constexpr int   MAX_RINGS   = 96;
static constexpr double STEP_GAP   = 0.34;  // iki adim arasi (saniye)

struct Track {
    float  last[3];
    double last_t;
    double next_step;
    float  speed;       // yumusatilmis yatay hiz (unit/s)
    float  vspeed;      // dikey hiz buyuklugu — ziplayani elemek icin
    bool   init;
};

static Track  g_tr[33];
static Ring   g_ring[MAX_RINGS];
static double g_born[MAX_RINGS];
static int    g_n = 0;

void reset() {
    memset(g_tr, 0, sizeof(g_tr));
    memset(g_ring, 0, sizeof(g_ring));
    memset(g_born, 0, sizeof(g_born));
    g_n = 0;
}

int         count()      { return g_n; }
const Ring& get(int i)   { return g_ring[i]; }

static void push_ring(const float p[3], int team, double now) {
    if (g_n >= MAX_RINGS) {
        // En eskiyi dusur (dizinin basi en eski degil; en kucuk dogum anini bul)
        int oldest = 0;
        for (int i = 1; i < g_n; ++i)
            if (g_born[i] < g_born[oldest]) oldest = i;
        g_ring[oldest] = g_ring[g_n - 1];
        g_born[oldest] = g_born[g_n - 1];
        --g_n;
    }
    Ring& r = g_ring[g_n];
    r.pos[0] = p[0]; r.pos[1] = p[1]; r.pos[2] = p[2];
    r.age01  = 0.f;
    r.team   = team;
    g_born[g_n] = now;
    ++g_n;
}

void update(uintptr_t hw, double now)
{
    using namespace sdk::offsets::hw;
    using cheats::g;

    // --- once yaslandir / sonenleri at ---
    float life = g.footstep_life < 0.2f ? 0.2f : g.footstep_life;
    for (int i = 0; i < g_n; ) {
        float a = (float)((now - g_born[i]) / life);
        if (a >= 1.f) {
            g_ring[i] = g_ring[g_n - 1];
            g_born[i] = g_born[g_n - 1];
            --g_n;
            continue;
        }
        g_ring[i].age01 = a;
        ++i;
    }

    if (!g.footsteps || !hw) return;

    auto* ents = *reinterpret_cast<uint8_t**>(hw + RVA_CL_ENTITIES_PTR);
    if (!ents) return;

    const int local_idx = *reinterpret_cast<int*>(hw + RVA_CL_PLAYERNUM) + 1;
    const int local_team = sdk::pinfo::get(hw, local_idx).team;

    for (int i = 1; i <= 32; ++i) {
        if (i == local_idx) continue;

        auto* ent = ents + (size_t)i * 3000;
        Track& T = g_tr[i];

        const int mdl = *reinterpret_cast<int*>(ent + entity::curstate_modelindex);
        if (mdl == 0) { T.init = false; continue; }

        const int fx = *reinterpret_cast<int*>(ent + entity::curstate_effects);
        if (fx & entity::EF_NODRAW) { T.init = false; continue; }

        // Olu ya da gorus alani disinda kalip bayatlamis oyuncu — ESP ile ayni olcut.
        if (sdk::player_dead(hw, i, ent) || !sdk::player_net_fresh(hw, ent, 2.5f)) {
            T.init = false;
            continue;
        }

        const float* o = reinterpret_cast<const float*>(ent + entity::origin);

        if (!T.init) {
            T.last[0] = o[0]; T.last[1] = o[1]; T.last[2] = o[2];
            T.last_t    = now;
            T.next_step = now;
            T.speed     = 0.f;
            T.vspeed    = 0.f;
            T.init      = true;
            continue;
        }

        const double dt = now - T.last_t;
        if (dt < 0.004) continue;              // cok kucuk aralik: gurultu

        const float dx = o[0] - T.last[0];
        const float dy = o[1] - T.last[1];
        const float dz = o[2] - T.last[2];

        // Yeniden dogma ya da gorus alanina donus: kosu degil, izlemeyi bastan
        // baslat. Yumusatma tek basina bu sicramayi elemiyordu.
        if (dx*dx + dy*dy > 64.f * 64.f) { T.init = false; continue; }

        const float inst  = sqrtf(dx*dx + dy*dy) / (float)dt;
        const float instv = fabsf(dz) / (float)dt;

        // Yumusatma: tek karelik sicramalar halka uretmesin.
        float k = (float)dt * 8.f;
        if (k > 1.f) k = 1.f;
        T.speed  += (inst  - T.speed)  * k;
        T.vspeed += (instv - T.vspeed) * k;

        T.last[0] = o[0]; T.last[1] = o[1]; T.last[2] = o[2];
        T.last_t  = now;

        // Takim filtresi
        const sdk::pinfo::Info& pi = sdk::pinfo::get(hw, i);
        if (!pi.valid) continue;
        if (!g.footstep_team && !sdk::pinfo::is_enemy(local_team, pi.team)) continue;

        // Ziplama/dusme sirasinda ayak sesi cikmaz.
        if (T.vspeed > 110.f) { T.next_step = now + 0.15; continue; }

        if (T.speed < g.footstep_minspeed) continue;
        if (now < T.next_step) continue;

        // Hizlandikca adim sikligi artar (kosu temposu).
        double gap = STEP_GAP * (double)(g.footstep_minspeed / (T.speed + 1.f));
        if (gap < 0.16) gap = 0.16;
        if (gap > 0.50) gap = 0.50;
        T.next_step = now + gap;

        // Ayak hizasi: origin merkez, hull ayakta +-36, comelmiste +-18.
        const bool  duck    = *reinterpret_cast<int*>(ent + entity::curstate_usehull) == 1;
        const float feet[3] = { o[0], o[1], o[2] - (duck ? 18.f : 36.f) };
        push_ring(feet, pi.team, now);
    }
}

} // namespace features::footsteps
