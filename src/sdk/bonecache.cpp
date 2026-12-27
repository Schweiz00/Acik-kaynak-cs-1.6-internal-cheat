#include "bonecache.h"
#include "offsets.h"
#include "../core/logger.h"

#include <windows.h>
#include <cmath>
#include <cstring>

namespace sdk::bones {

int g_captures  = 0;
int g_rejects   = 0;
int g_bone_hits = 0;
int g_bone_miss = 0;

static Entry g_cache[33];   // 1..32 oyuncu slotu
static Hit   g_hit[33];

// -------------------------------------------------------------------------
//  studiohdr_t alan offsetleri — MDL dosya formatı (parse ile doğrulandı,
//  bkz. bonecache.h). Sabitler engine'den DEĞİL dosyadan gelir, bu yüzden
//  oyun güncellemesi bunları değiştirmez.
// -------------------------------------------------------------------------
static constexpr uint32_t MDL_IDST        = 0x54534449u;  // "IDST"
static constexpr int      MDL_VERSION     = 10;
static constexpr size_t   HDR_NUMBONES    = 140;
static constexpr size_t   HDR_BONEINDEX   = 144;
static constexpr size_t   BONE_STRIDE     = 112;          // adı ilk 32 bayt
static constexpr size_t   HDR_NUMHITBOXES = 156;
static constexpr size_t   HDR_HITBOXINDEX = 160;

// mstudiobbox_t
static constexpr size_t   HB_STRIDE = 32;
static constexpr size_t   HB_BONE   = 0;
static constexpr size_t   HB_GROUP  = 4;
static constexpr size_t   HB_BBMIN  = 8;
static constexpr size_t   HB_BBMAX  = 20;

// HLSDK HITGROUP_*
// Noktayı görünürlük listesine ekle; oyuncudan uzağa düşen bozuk nokta alınmaz.
static void add_body(Entry& e, const float* w, const float* o) {
    if (e.n_body >= MAX_BODY) return;
    const float dx = w[0] - o[0], dy = w[1] - o[1], dz = w[2] - o[2];
    if (!(dx*dx + dy*dy + dz*dz <= 90.f * 90.f)) return;
    for (int k = 0; k < 3; ++k) e.body[e.n_body][k] = w[k];
    ++e.n_body;
}

static constexpr int HG_HEAD     = 1;
static constexpr int HG_CHEST    = 2;
static constexpr int HG_STOMACH  = 3;
static constexpr int HG_LEFTLEG  = 6;
static constexpr int HG_RIGHTLEG = 7;

// Bazı özel modellerde (santa, dm_t_model, yoda...) bütün kutuların grubu 0
// bırakılmış. Orada bölge, kutunun bağlı olduğu iskelet kemiğinden anlaşılır.
static int group_from_bone(const uint8_t* bone) {
    char n[33];
    memcpy(n, bone, 32);
    n[32] = '\0';
    if (strncmp(n, "Bip01 ", 6) != 0) return 0;
    const char* b = n + 6;
    if (!strcmp(b, "Head"))                          return HG_HEAD;
    if (!strcmp(b, "Spine2") || !strcmp(b, "Spine3")) return HG_CHEST;
    if (!strcmp(b, "Pelvis") || !strcmp(b, "Spine"))  return HG_STOMACH;
    if (!strcmp(b, "L Foot"))                        return HG_LEFTLEG;
    if (!strcmp(b, "R Foot"))                        return HG_RIGHTLEG;
    return 0;
}

// bonetransform: float[128][3][4], ROW-MAJOR, translasyon [i][3].
//   world = M * p   (VectorTransform)
static inline void xform(const float* m, const float* p, float* out) {
    out[0] = m[0]*p[0] + m[1]*p[1] + m[2] *p[2] + m[3];
    out[1] = m[4]*p[0] + m[5]*p[1] + m[6] *p[2] + m[7];
    out[2] = m[8]*p[0] + m[9]*p[1] + m[10]*p[2] + m[11];
}

// Kafada merkeze giden mermi, arkadan ve yandan bakınca önce göğüs ya da kol
// kutusuna giriyordu (kusursuz atışların %14'ü). Merkez ile kutunun tepesi arasının
// yarısı kadar yukarıda bu %5'e iner, tepeye de pay kalır.
static constexpr float HEAD_UP = 0.5f;

static void raise(const float* m, const float* half, float* p) {
    const float* up = m + 8;                              // dünyanın yukarısı, kemik uzayında
    float reach = 1.0e6f;                                 // o yönde kutunun kenarına kadar
    for (int k = 0; k < 3; ++k)
        if (fabsf(up[k]) > 1.0e-3f && half[k] < reach * fabsf(up[k])) reach = half[k] / fabsf(up[k]);
    for (int k = 0; k < 3; ++k) p[k] += HEAD_UP * reach * up[k];
}

static float* entity_vec(uintptr_t hw, int idx, uintptr_t off) {
    auto* ents = *reinterpret_cast<uint8_t**>(hw + sdk::offsets::hw::RVA_CL_ENTITIES_PTR);
    return ents ? reinterpret_cast<float*>(ents + (size_t)idx * 3000 + off) : nullptr;
}

// O an kurulu kemiklerden idx'in noktalarını çıkarır.
static bool collect(uintptr_t hw, int idx, Entry& e) {
    if (!hw || idx < 1 || idx > 32) return false;

    using namespace sdk::offsets::hw;

    // En iyi aday seçimi:
    //   head/chest/stomach → EN BÜYÜK HACİMLİ kutu (ör. göğüste Spine2)
    //   legs               → EN ALÇAK dünya Z'si (ayak)
    float best_vol[S_COUNT] = { -1.f, -1.f, -1.f, -1.f };

    __try {
        auto* hdr = *reinterpret_cast<uint8_t**>(hw + RVA_PSTUDIOHDR);
        if (!hdr) return false;

        // --- studiohdr doğrulaması: yanlış pointer'dan çöp okumayı engeller
        if (*reinterpret_cast<uint32_t*>(hdr) != MDL_IDST)   return false;
        if (*reinterpret_cast<int*>(hdr + 4) != MDL_VERSION) return false;

        int numbones = *reinterpret_cast<int*>(hdr + HDR_NUMBONES);
        int numhit   = *reinterpret_cast<int*>(hdr + HDR_NUMHITBOXES);
        int hitidx   = *reinterpret_cast<int*>(hdr + HDR_HITBOXINDEX);
        int boneidx  = *reinterpret_cast<int*>(hdr + HDR_BONEINDEX);
        // Silah / viewmodel studiohdr'lari (numbones 1, numhit 1, group 0)
        // player modeli sanilmasin. Ozel modeller 9 kemige kadar iniyor.
        if (numbones < 8 || numbones > 128 || boneidx <= 0) return false;
        if (numhit   < 4  || numhit   > 256) return false;
        if (hitidx   <= 0)                   return false;

        const float* bt = reinterpret_cast<const float*>(hw + RVA_BONETRANSFORM);
        const auto*  el = *reinterpret_cast<uint8_t**>(hw + RVA_CL_ENTITIES_PTR);
        if (!el) return false;
        const float* org = reinterpret_cast<const float*>(
                               el + (size_t)idx * 3000 + entity::origin);

        bool grouped = false;
        for (int i = 0; i < numhit && !grouped; ++i)
            grouped = *reinterpret_cast<const int*>(
                          hdr + hitidx + (size_t)i * HB_STRIDE + HB_GROUP) != 0;

        for (int i = 0; i < numhit; ++i) {
            const uint8_t* hb = hdr + hitidx + (size_t)i * HB_STRIDE;
            int bone  = *reinterpret_cast<const int*>(hb + HB_BONE);
            int group = *reinterpret_cast<const int*>(hb + HB_GROUP);
            if (bone < 0 || bone >= numbones) continue;
            if (!grouped) group = group_from_bone(hdr + boneidx + (size_t)bone * BONE_STRIDE);

            const float* mn = reinterpret_cast<const float*>(hb + HB_BBMIN);
            const float* mx = reinterpret_cast<const float*>(hb + HB_BBMAX);

            // Kutu merkezi BONE uzayında, sonra dünyaya taşı.
            const float* m = bt + (size_t)bone * 12;
            const float c[3] = { (mn[0] + mx[0]) * 0.5f,
                                 (mn[1] + mx[1]) * 0.5f,
                                 (mn[2] + mx[2]) * 0.5f };
            float w[3];
            xform(m, c, w);
            add_body(e, w, org);
            float aim[3] = { w[0], w[1], w[2] };
            if (group == HG_HEAD) {
                const float half[3] = { mx[0] - c[0], mx[1] - c[1], mx[2] - c[2] };
                float top[3] = { c[0], c[1], c[2] };
                raise(m, half, top);
                xform(m, top, aim);
                // Köşeden yalnız kafanın kenarı görünüyorsa merkez kapalıdır.
                for (int ax = 0; ax < 3; ++ax) {
                    for (int sg = -1; sg <= 1; sg += 2) {
                        float q[3] = { c[0], c[1], c[2] }, wq[3];
                        q[ax] += half[ax] * 0.8f * sg;
                        xform(m, q, wq);
                        add_body(e, wq, org);
                    }
                }
            }

            int slot;
            switch (group) {
                case HG_HEAD:     slot = S_HEAD;    break;
                case HG_CHEST:    slot = S_CHEST;   break;
                case HG_STOMACH:  slot = S_STOMACH; break;
                case HG_LEFTLEG:
                case HG_RIGHTLEG: slot = S_LEGS;    break;
                default: continue;
            }

            // Seçim ölçütü
            float metric;
            if (slot == S_LEGS) {
                metric = -w[2];                       // en alçak Z kazanır
            } else {
                float dx = mx[0] - mn[0], dy = mx[1] - mn[1], dz = mx[2] - mn[2];
                metric = dx * dy * dz;                // en büyük hacim kazanır
            }
            if (metric <= best_vol[slot]) continue;

            best_vol[slot] = metric;
            for (int k = 0; k < 3; ++k) e.pt[slot][k] = aim[k];
            e.mask |= (uint8_t)(1u << slot);
        }

        e.time = static_cast<float>(*reinterpret_cast<double*>(hw + RVA_CL_TIME));
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }

    if (!e.mask && !e.n_body) return false;

    // Guvenlik: global bone matrisi gercekten BU entity'ye mi ait?
    // o_DrawPlayer bazi durumlarda kemik kurmadan donebilir; o zaman
    // dword_278EC40 onceki cizilen entity'den kalir. Yanlis oyuncunun
    // kemigi (basqa slotun govdesi) "kafa" sanilip oraya kilitlenmesin.
    if (e.mask & (1u << S_HEAD)) {
        auto* ents = *reinterpret_cast<uint8_t**>(hw + RVA_CL_ENTITIES_PTR);
        if (ents) {
            const float* o = reinterpret_cast<const float*>(
                                 ents + (size_t)idx * 3000 + entity::origin);
            const float dx = e.pt[S_HEAD][0] - o[0];
            const float dy = e.pt[S_HEAD][1] - o[1];
            const float dz = e.pt[S_HEAD][2] - o[2];
            const bool fin = o[0] == o[0] && o[1] == o[1] && o[2] == o[2] &&
                             e.pt[S_HEAD][0] == e.pt[S_HEAD][0] &&
                             e.pt[S_HEAD][1] == e.pt[S_HEAD][1] &&
                             e.pt[S_HEAD][2] == e.pt[S_HEAD][2];
            if (!fin || !(dx * dx + dy * dy + dz * dz <= 90.f * 90.f) ||
                !(dz > -60.f && dz < 75.f)) {
                return false;
            }
        }
    }
    return true;
}

void capture(uintptr_t hw, int idx) {
    using namespace sdk::offsets::hw;
    Entry e;
    if (!collect(hw, idx, e)) { g_rejects++; return; }

    g_cache[idx] = e;
    g_captures++;

    // -------------------------------------------------------------------
    //  TEŞHİS (ilk 3 yakalama): kemik zincirinin gerçekten doğru dünya
    //  koordinatı ürettiği gözle doğrulanabilsin.
    //
    //  Beklenen: ayakta duran oyuncuda kafa noktasi (merkezin ~2 ustu) origin'e
    //  gore ~(10.6, -2.5, +21.6) (yaw'a gore doner) → dz ~+19..+26. Comelikte
    //  origin.z 18 asagi kaydigi icin dz yine ~+22 kalir. Bone matrisleri
    //  StudioSetupBones icinde entity orientation matrisi (origin+angles) ile
    //  concat edilir; dword_278EC40 zaten DUNYA uzayindadir, ekstra donusum
    //  YOK. (Eski hata: yakalama silah StudioMergeBones'undan SONRA
    //  yapiliyordu; bonetransform[7] koprucuk kemigine eziliyordu → dz ~+14,
    //  yatay offset ~0-3 ve kare kare oynak. Artik StudioSetupBones
    //  donusunde yakalaniyor.)
    // -------------------------------------------------------------------
    static int s_logged = 0;
    if (s_logged < 3 && (e.mask & (1u << S_HEAD))) {
        auto* ents = *reinterpret_cast<uint8_t**>(hw + RVA_CL_ENTITIES_PTR);
        if (ents) {
            const float* o = reinterpret_cast<const float*>(
                                 ents + (size_t)idx * 3000 + entity::origin);
            core::log::info("bone[%d] head=(%.1f %.1f %.1f) origin=(%.1f %.1f %.1f)"
                            " dz=%+.1f mask=0x%X",
                            idx,
                            e.pt[S_HEAD][0], e.pt[S_HEAD][1], e.pt[S_HEAD][2],
                            o[0], o[1], o[2],
                            e.pt[S_HEAD][2] - o[2], (unsigned)e.mask);
            ++s_logged;
        }
    }
}

void capture_hit(uintptr_t hw, int idx, float turn) {
    using namespace sdk::offsets::hw;
    const float* t = entity_vec(hw, idx, entity::curstate_msg_time);
    if (!t || idx < 1 || idx > 32) return;
    const float* o = entity_vec(hw, idx, entity::origin);
    const float  a = turn * 0.01745329252f, c = cosf(a), n = sinf(a);

    Entry e;
    Hit   h;
    h.time = *t;
    if (collect(hw, idx, e)) h.mask = e.mask;
    for (int k = 0; k < S_COUNT; ++k) {
        const float x = e.pt[k][0] - o[0], y = e.pt[k][1] - o[1];
        h.off[k][0] = x * c - y * n;
        h.off[k][1] = x * n + y * c;
        h.off[k][2] = e.pt[k][2] - o[2];
    }
    g_hit[idx] = h;
}

bool needs_hit(uintptr_t hw, int idx) {
    const float* t = entity_vec(hw, idx, sdk::offsets::hw::entity::curstate_msg_time);
    return t && idx >= 1 && idx <= 32 && *t != g_hit[idx].time;
}

const Hit* hit(uintptr_t hw, int idx) {
    constexpr float MAX_AGE = 0.12f;
    const float* t = entity_vec(hw, idx, sdk::offsets::hw::entity::curstate_msg_time);
    if (!t || idx < 1 || idx > 32) return nullptr;
    const Hit& h = g_hit[idx];
    return h.mask && fabsf(*t - h.time) <= MAX_AGE ? &h : nullptr;
}

const Entry* get(uintptr_t hw, int idx, float max_age) {
    if (!hw || idx < 1 || idx > 32) return nullptr;
    const Entry& e = g_cache[idx];
    if (!e.mask && !e.n_body) return nullptr;

    float now = static_cast<float>(*reinterpret_cast<double*>(hw + sdk::offsets::hw::RVA_CL_TIME));
    float age = now - e.time;
    // Harita değişiminde cl.time geri sarar → negatif yaş de bayat sayılır.
    if (age < 0.f || age > max_age) return nullptr;
    return &e;
}

} // namespace sdk::bones
