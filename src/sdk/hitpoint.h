#pragma once
// =========================================================================
//  Merminin sunucuda sayılacağı nokta.
//
//  Sunucu ateş komutunu işlerken oyuncuları, o komut gönderilirken bizde olan
//  son paketteki yerlerine geri alır (hw.dll SV_SetupMove 0xA8EBF, gecikme
//  0xA8B7F, sv_unlagsamples varsayılanı 1). ex_interp paket aralığından uzunsa
//  aradaki fark kadar daha eskiye gider. Ekrandaki yer ise ara değerdir, koşan
//  oyuncuda birkaç birim ayrı düşer.
//
//  Geri alınan yalnız konumdur; duruş bonecache'teki sunucu iskeletindendir.
// =========================================================================
#include <cstdint>
#include <cstring>
#include "bonecache.h"
#include "offsets.h"

namespace sdk::hitpoint {

// Sunucu son paketten ne kadar daha eskiye gider (saniye)?
inline float rewind(uintptr_t hw)
{
    using namespace offsets::hw;
    const int seq  = *reinterpret_cast<const int*>(hw + RVA_CL_SEQ_OUTGOING);
    const int mask = *reinterpret_cast<const int*>(hw + RVA_CL_SEQ_MASK);
    const int lerp = *reinterpret_cast<const int16_t*>(             // usercmd_t::lerp_msec
                         hw + RVA_CL_COMMANDS + 76u * ((seq - 1) & mask));
    const float rate = *reinterpret_cast<const float*>(hw + RVA_CL_UPDATERATE);
    if (lerp <= 0 || !(rate >= 10.f)) return 0.f;
    const float more = (lerp < 100 ? lerp : 100) * 0.001f - 1.f / rate;
    return more > 0.002f ? more : 0.f;
}

// Oyuncunun geri alınacağı yer.
inline void origin(uintptr_t hw, int idx, const uint8_t* ent, float out[3])
{
    constexpr int N = 16;                              // 0,1 sn'yi 100 paket/sn'de karşılar
    struct Past { int n; float t[N], o[N][3]; };
    static Past s_past[33];

    Past& p = s_past[idx];
    const float  t = *reinterpret_cast<const float*>(ent + offsets::hw::entity::curstate_msg_time);
    const float* o = reinterpret_cast<const float*>(ent + offsets::hw::entity::curstate_origin);
    if (p.n && t < p.t[(p.n - 1) % N]) p.n = 0;        // harita değişti
    if (!p.n || t > p.t[(p.n - 1) % N]) {
        p.t[p.n % N] = t;
        memcpy(p.o[p.n % N], o, sizeof(p.o[0]));
        ++p.n;
    }
    memcpy(out, o, sizeof(p.o[0]));

    const float at = t - rewind(hw);
    int i = p.n - 1;
    while (i > 0 && i > p.n - N && p.t[i % N] > at) --i;
    if (i == p.n - 1) return;

    const float *a = p.o[i % N], *b = p.o[(i + 1) % N];
    const float ta = p.t[i % N], tb = p.t[(i + 1) % N];
    const float f = at > ta ? (at - ta) / (tb - ta) : 0.f;
    const float x = b[0] - a[0], y = b[1] - a[1], z = b[2] - a[2];
    if (x * x + y * y + z * z > 64.f * 64.f) return;   // ışınlanan geri alınmaz
    for (int k = 0; k < 3; ++k) out[k] = a[k] + f * (b[k] - a[k]);
}

// slot'un nişan noktası sunucuda nerede? shown: ekrandaki yeri; oyuncu bu pakette
// çizilmediyse sunucudaki duruşu bilinmez, ekrandaki kullanılır.
inline void get(uintptr_t hw, int idx, const uint8_t* ent, int slot,
                const float shown[3], float out[3])
{
    const float* drawn = reinterpret_cast<const float*>(ent + offsets::hw::entity::origin);
    const bones::Hit* h = bones::hit(hw, idx);
    const bool known = h && (h->mask & (1u << slot));
    origin(hw, idx, ent, out);
    for (int k = 0; k < 3; ++k) out[k] += known ? h->off[slot][k] : shown[k] - drawn[k];
}

} // namespace sdk::hitpoint
