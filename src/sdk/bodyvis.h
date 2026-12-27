#pragma once
// =========================================================================
//  ESP yeşil/kırmızı: düşmanın modelinden bir parça vurulabilir durumda mı?
//
//  Noktalar modelin o karedeki gerçek hitbox'larıdır (kafa, kollar, eller,
//  gövde, bacaklar, ayaklar) ve kafanın kenarlarıdır. Tek bir nokta açıksa
//  yeşil, hepsi kapalıysa kırmızı.
//
//  Tamamen kapalı düşmanda bütün noktalar denendiği için tarama kareye
//  sığmazsa sonraki karede kaldığı yerden sürer; bitene kadar eski sonuç kalır.
//  Tarama son görünen noktadan başlar, açıktaki düşman tek ışına mal olur.
// =========================================================================
#include <cstdint>
#include "bonecache.h"
#include "hitbox_fallback.h"
#include "trace.h"

namespace sdk::bodyvis {

struct Scan {
    double next = 0.0;      // yeni tarama bu andan önce başlamaz
    int    hint = 0;        // son görünen nokta
    int    done = 0;        // bu taramada denenen nokta sayısı
    bool   vis  = false;
};

inline void update(uintptr_t hw, const float eye[3], const uint8_t* ent,
                   const float o[3], bool crouched, int idx, double now,
                   int& budget, Scan& s)
{
    if (s.done == 0 && now < s.next) return;

    float fb[bones::S_COUNT][3];
    const float (*pts)[3] = fb;
    int n = bones::S_COUNT;
    if (const bones::Entry* e = bones::get(hw, idx, 0.25f); e && e->n_body > 0) {
        pts = e->body;
        n   = e->n_body;
    } else {
        for (int k = 0; k < n; ++k) hb_fallback::point(ent, o, k, crouched, fb[k]);
    }

    for (; s.done < n; ++s.done) {
        if (budget <= 0) return;
        --budget;
        const int k = (s.hint + s.done) % n;
        if (trace::visible(hw, eye, pts[k], idx, true)) {
            s.vis  = true;
            s.hint = k;
            s.done = 0;
            s.next = now + 0.033;
            return;
        }
    }
    s.vis  = false;
    s.done = 0;
    s.next = now + 0.033;
}

} // namespace sdk::bodyvis
