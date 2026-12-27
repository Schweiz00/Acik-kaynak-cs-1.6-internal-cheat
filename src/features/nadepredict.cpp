#include "nadepredict.h"
#include "cheats.h"
#include "../sdk/offsets.h"
#include "../sdk/trace.h"
#include "../sdk/localview.h"

#include <windows.h>
#include <cmath>
#include <cstring>

namespace features::nadepredict {

static Path   g_path[MAX_PATHS];
static int    g_n = 0;

// 63 adim x 1/16 sn = 3,9 sn: en dik atis bile (750 / 400 x 2 = 3,75 sn) yere iner.
static constexpr float SIM_DT   = 1.f / 16.f;
static constexpr float SV_GRAV  = 800.f;
static constexpr float NO_FUSE  = 1.0e9f;

// cl.simvel: hw.dll 0x1DC1C50 bunu ref_params.simvel'e (@88) kopyalar.
static constexpr uintptr_t RVA_CL_SIMVEL       = 0x108AEF4;
static constexpr uintptr_t RVA_GetModelByIndex = 0x87D40;

// Ucustaki bombalarin izi (entity numarasiyla).
static constexpr int MAX_ENT = 1024;
struct Track {
    float  pos[3];
    double t;        // son kare
    double born;     // ilk goruldugu an ~ atilma ani
    double moved;    // en son hareket ettigi an
    bool   ok;
};
static Track g_tr[MAX_ENT];

void reset() {
    g_n = 0;
    memset(g_path, 0, sizeof(g_path));
    memset(g_tr, 0, sizeof(g_tr));
}
int         count()    { return g_n; }
const Path& get(int i) { return g_path[i]; }

// mp.dll ShootTimed2 (HE, 0x1008369D) ve ShootTimed / ShootSmokeGrenade
// (0x10083869, 0x10083FA2) degerleri. Yercekimi ve surtunme delta.lst'te
// entity'ler icin yok, yani agdan gelmez. HE ve flash atildiktan 1,5 sn sonra
// havada bile patlar; duman yere inmeden acilmaz.
struct Physics { float gravity, friction, fuse; };
static Physics physics_of(int kind) {
    if (kind == K_HE)    return { 0.55f, 0.7f, 1.5f };
    if (kind == K_FLASH) return { 0.50f, 0.8f, 1.5f };
    return { 0.50f, 0.8f, NO_FUSE };
}

// ---------------------------------------------------------------- simulasyon
static void simulate(uintptr_t hw, const float p0[3], const float v0[3],
                     const Physics& ph, int max_bounce, int kind, Path& out)
{
    out.n = 0;
    out.first_hit = -1;
    out.kind      = kind;

    float p[3] = { p0[0], p0[1], p0[2] };
    float v[3] = { v0[0], v0[1], v0[2] };

    const float accel   = SV_GRAV * ph.gravity;
    const float backoff = 2.f - ph.friction;           // GoldSrc ClipVelocity

    int   bounces = 0;
    float t       = 0.f;
    bool  ended   = false;      // patladi, durdu ya da sekme siniri doldu

    auto add = [&out](const float q[3]) {
        out.pts[out.n][0] = q[0]; out.pts[out.n][1] = q[1]; out.pts[out.n][2] = q[2];
        ++out.n;
    };
    add(p);

    while (out.n < MAX_PTS) {
        const float dt = (ph.fuse - t < SIM_DT) ? ph.fuse - t : SIM_DT;
        if (dt < 0.001f) { ended = true; break; }      // patlama ani

        const float np[3] = { p[0] + v[0] * dt,
                              p[1] + v[1] * dt,
                              p[2] + v[2] * dt - 0.5f * accel * dt * dt };

        sdk::trace::Result tr;
        sdk::trace::line(hw, p, np, tr);

        if (!tr.hit) {
            p[0] = np[0]; p[1] = np[1]; p[2] = np[2];
            v[2] -= accel * dt;
            t += dt;
            add(p);
            continue;
        }

        if (out.first_hit < 0) out.first_hit = out.n;
        add(tr.end);

        // Adimin carpmaya kadar gecen payi
        float full = 0.f, done = 0.f;
        for (int k = 0; k < 3; ++k) {
            full += (np[k] - p[k])     * (np[k] - p[k]);
            done += (tr.end[k] - p[k]) * (tr.end[k] - p[k]);
        }
        const float part = full > 0.f ? dt * sqrtf(done / full) : 0.f;
        v[2] -= accel * part;
        t += part;

        // ClipVelocity, ardindan yuzey surtunmesi (teget bilesen soner);
        // yuzeyden hafif ayir ki ayni karede tekrar carpmasin.
        const float d = (v[0]*tr.norm[0] + v[1]*tr.norm[1] + v[2]*tr.norm[2]) * backoff;
        for (int k = 0; k < 3; ++k) {
            v[k] = (v[k] - tr.norm[k] * d) * 0.85f;
            p[k] = tr.end[k] + tr.norm[k] * 0.8f;
        }

        const float sp2 = v[0]*v[0] + v[1]*v[1] + v[2]*v[2];
        if (++bounces > max_bounce || sp2 < 400.f) { ended = true; break; }
    }

    // Hic carpmadan adim biterse (haritanin disi) havaya inis halkasi cizilmez.
    out.has_land = ended || out.first_hit >= 0;
    out.land[0] = p[0]; out.land[1] = p[1]; out.land[2] = p[2];
}

// ---------------------------------------------------------------- yardimcilar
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

// model_t* -> name (model_t'nin ilk alani char name[64])
static const char* model_name(const void* model) {
    const char* c = static_cast<const char*>(model);
    if (!c) return nullptr;
    __try {
        return (c[0] >= 32 && c[0] <= 126) ? c : nullptr;   // kabaca dogrula
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

static int kind_from_name(const char* nm) {
    if (str_has(nm, "hegren"))    return K_HE;
    if (str_has(nm, "flashbang")) return K_FLASH;
    if (str_has(nm, "smokegren")) return K_SMOKE;
    if (str_has(nm, "grenade"))   return K_OTHER;
    return -1;
}

// Yerel oyuncunun elindeki bomba (p_hegrenade.mdl ...), bomba degilse -1.
static int held_kind(uintptr_t hw, const uint8_t* local) {
    using Fn = const void*(__cdecl*)(int);
    const int wm = *reinterpret_cast<const int*>(
                       local + sdk::offsets::hw::entity::curstate_weaponmodel);
    if (wm <= 0) return -1;
    const void* model = nullptr;
    __try {
        model = reinterpret_cast<Fn>(hw + RVA_GetModelByIndex)(wm);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    return kind_from_name(model_name(model));
}

// ---------------------------------------------------------------- update
void update(uintptr_t hw, double now)
{
    using namespace sdk::offsets::hw;
    using cheats::g;

    g_n = 0;
    if (!hw) return;
    if (!g.nade_predict && !g.nade_preview) return;

    auto* ents = *reinterpret_cast<uint8_t**>(hw + RVA_CL_ENTITIES_PTR);
    if (!ents) return;

    int max_b = g.nade_bounces;
    if (max_b < 0)  max_b = 0;
    if (max_b > 10) max_b = 10;

    // ---------------------------------------------------------------
    //  1) ONIZLEME — simdi atsam nereye duser
    // ---------------------------------------------------------------
    if (g.nade_preview && g_n < MAX_PATHS) {
        const int local_idx = *reinterpret_cast<int*>(hw + RVA_CL_PLAYERNUM) + 1;
        auto* lb = ents + (size_t)local_idx * 3000;
        const float* lo = reinterpret_cast<const float*>(lb + entity::origin);
        // Oyuncu hizi delta.lst'te yok, entity'de hep 0 gelir; kosarak atista
        // gercek hiz cl.simvel'dedir.
        const float* lv = reinterpret_cast<const float*>(hw + RVA_CL_SIMVEL);

        const float* va = reinterpret_cast<const float*>(hw + RVA_CL_VIEWANGLES);
        const float* pa = reinterpret_cast<const float*>(hw + RVA_CL_PUNCHANGLE);

        // CS WeaponIdle (mp.dll 0x100080A0): v_angle + punchangle, aci duzeltmesi, hiz
        const float ay = va[1] + pa[1];
        float ax = va[0] + pa[0];
        if (ax < 0.f) ax = -10.f + ax * ((90.f - 10.f) / 90.f);
        else          ax = -10.f + ax * ((90.f + 10.f) / 90.f);

        float vel = (90.f - ax) * 6.f;
        if (vel > 750.f) vel = 750.f;
        if (vel < 0.f)   vel = 0.f;

        const float D2R = 3.14159265f / 180.f;
        const float cp = cosf(ax * D2R), sp = sinf(ax * D2R);
        const float cy = cosf(ay * D2R), sy = sinf(ay * D2R);
        const float fwd[3] = { cp * cy, cp * sy, -sp };

        // goz hizasi (comelmede alcalir) + 16 unit ileri
        const bool  duck = *reinterpret_cast<const int*>(lb + entity::curstate_usehull) == 1;
        const float eye  = sdk::localview::eye_height(hw, duck);
        const float src[3] = { lo[0] + fwd[0] * 16.f,
                               lo[1] + fwd[1] * 16.f,
                               lo[2] + eye + fwd[2] * 16.f };

        float v0[3] = { fwd[0] * vel + lv[0],
                        fwd[1] * vel + lv[1],
                        fwd[2] * vel + lv[2] };

        simulate(hw, src, v0, physics_of(held_kind(hw, lb)), max_b, K_PREVIEW, g_path[g_n]);
        ++g_n;
    }

    // ---------------------------------------------------------------
    //  2) CANLI BOMBALAR
    // ---------------------------------------------------------------
    if (!g.nade_predict) return;

    // ---------------------------------------------------------------
    //  GUVENLIK: oyuncu disi entity'lere HAM DIZI ile erisMEyiz.
    //
    //  ESP yalnizca 1..32 (oyuncular) okuyor ve bu dizinin her zaman
    //  gecerli oldugu araliktir. Bombalar icin daha yukari indekslere
    //  cikmak gerekiyor; ham `ents + i*3000` ile 512'ye kadar gitmek
    //  dizinin sonunu asip okuma ihlali verebilir (cl_entities boyutu
    //  haritanin max_edicts'ine gore degisir).
    //
    //  Bunun yerine motorun KENDI erisimcisini kullaniyoruz:
    //  pfnGetEntityByIndex sinir kontrolunu kendisi yapar ve gecersiz
    //  indekste null doner.
    // ---------------------------------------------------------------
    using PfnGetEnt = void*(__cdecl*)(int);
    auto get_ent = reinterpret_cast<PfnGetEnt>(hw + RVA_FN_GetEntityByIndex);

    int num = *reinterpret_cast<int*>(hw + RVA_CL_NUM_ENTITIES);
    if (num <= 33 || num > 1024) num = 0;   // supheli deger -> tarama yok

    for (int i = 33; i < num && g_n < MAX_PATHS; ++i) {
        uint8_t* ent = nullptr;
        __try {
            ent = reinterpret_cast<uint8_t*>(get_ent(i));
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            break;
        }
        if (!ent) continue;

        const int mdl = *reinterpret_cast<int*>(ent + entity::curstate_modelindex);
        const int kind = mdl == 0 ? -1 : kind_from_name(model_name(
                             *reinterpret_cast<void**>(ent + entity::model_ptr)));
        Track& T = g_tr[i];
        if (kind < 0) { T.ok = false; continue; }

        const float* o  = reinterpret_cast<const float*>(ent + entity::origin);
        const float* ev = reinterpret_cast<const float*>(ent + entity::curstate_velocity);

        float v[3] = { ev[0], ev[1], ev[2] };
        float sp2 = v[0]*v[0] + v[1]*v[1] + v[2]*v[2];

        const float dx = o[0] - T.pos[0], dy = o[1] - T.pos[1], dz = o[2] - T.pos[2];
        // Bos kalan slot eski modeli tasir; yeni bomba ayni slota gelince konum
        // sicrar. Bunu hiz sanma, izlemeyi bastan baslat.
        if (!T.ok || dx*dx + dy*dy + dz*dz > 128.f * 128.f) {
            T.born = T.moved = now;
            T.ok   = true;
        } else if (sp2 < 1.f) {
            // Ag velocity'si bos geldiyse origin farkindan turet.
            const double dt = now - T.t;
            if (dt > 0.0005 && dt < 0.5) {
                v[0] = dx / (float)dt;
                v[1] = dy / (float)dt;
                v[2] = dz / (float)dt;
                sp2 = v[0]*v[0] + v[1]*v[1] + v[2]*v[2];
            }
        }
        T.pos[0] = o[0]; T.pos[1] = o[1]; T.pos[2] = o[2];
        T.t = now;

        if (sp2 < 100.f) continue;            // yerde duruyor — yorunge yok

        if (now - T.moved > 0.5) T.born = now;   // duran slot yeniden kullanildi
        T.moved = now;

        Physics ph = physics_of(kind);
        const float gr = *reinterpret_cast<const float*>(ent + entity::curstate_gravity);
        const float fr = *reinterpret_cast<const float*>(ent + entity::curstate_friction);
        if (gr > 0.f) ph.gravity  = gr;
        if (fr > 0.f) ph.friction = fr;

        // Kalan sure; gec goruldugu icin bitmis sayilan bombada en az bir adim.
        const float left = ph.fuse - (float)(now - T.born);
        ph.fuse = left > SIM_DT ? left : SIM_DT;

        simulate(hw, o, v, ph, max_b, kind, g_path[g_n]);
        ++g_n;
    }
}

} // namespace features::nadepredict
