#pragma once
// =========================================================================
//  Oyuncu entity canlilik / olum ve ag tazeligi ortak testleri.
//
//  CS 1.6 client entity_state alanlari (canli probe ile dogrulandi):
//    - Olu oyuncu/ceset:
//        * sequence 101..110  (deat1..death3, head, gutshot, left/back/
//          right/forward, crouch_die — 9/9 player modelinde ayni)
//        * renderfx == 17     (kRenderFxDeadPlayer)
//        * movetype == 6      (MOVETYPE_TOSS — sunucu Killed() aninda atar;
//                              olumun ILK snapshot'inda gorunur. Oyun
//                              kaydinda olumler hep 3 -> 6 -> 0 sirasinda)
//        * movetype == 0 && gaitsequence == 0  (yere dusmus ceset)
//        * weaponmodel == 0 && gaitsequence == 0 (silah birakilmis ceset)
//    - Canli oyuncu: movetype 3 (WALK) / 5 (LADDER), gaitsequence > 0,
//      weaponmodel != 0, sequence <= 100.
//
//  DIKKAT: curstate.health uzak oyuncularda 0 geliyor (delta'da
//  gonderilmiyor) -> canlilik testinde KULLANILMAZ.
//
//  DIKKAT: curstate.msg_time, PVS disinda kalan (artik guncellenmeyen)
//  entity slotlarinda dakikalarca eski kalir. Bu yuzden "ag tazeligi"
//  filtresi PVS'ten cikmis hayalet slotlari ve eski kopyalari eler.
//  (Hareket etmeyen ama PVS icindeki canli oyuncu her snapshot'ta
//  guncellendigi icin msg_time'i tazedir; bu yuzden frame/origin
//  donmasi hayalet sayilmaz.)
// =========================================================================
#include <cstdint>
#include <cmath>
#include <windows.h>
#include "offsets.h"

namespace sdk {

inline bool player_entity_dead(const uint8_t* ent) {
    if (!ent) return true;
    using namespace sdk::offsets::hw::entity;
    const int seq  = *reinterpret_cast<const int*>(ent + curstate_sequence);
    const int mvt  = *reinterpret_cast<const int*>(ent + curstate_movetype);
    const int gseq = *reinterpret_cast<const int*>(ent + curstate_gaitsequence);
    const int rfx  = *reinterpret_cast<const int*>(ent + curstate_renderfx);
    const int wm   = *reinterpret_cast<const int*>(ent + curstate_weaponmodel);

    if (rfx == RENDERFX_DEAD_PLAYER) return true;
    // Yürüyen ya da merdivendeki oyuncu canlıdır: ölüm anında sunucu bunu 6
    // yapar. Aşağıdaki kurallar standart modele göredir; dizi numaraları farklı
    // özel modelleri ve silah modeli taşımayan zombileri ölü sayarlardı.
    if (mvt == 3 || mvt == 5) return false;

    // CS 1.6 player modeli: 97..100 canli flinch/shield; 101..110 olum
    // animasyonlari (109 forward, 110 crouch_die).
    if (seq >= 101 && seq <= 110) return true;
    // Sunucu Killed() icinde movetype = MOVETYPE_TOSS yapar; ilk snapshot.
    if (mvt == 6) return true;
    // Yere inmis ceset veya silahi dusurulmus hareketsiz govde.
    if (mvt == 0 && gseq == 0) return true;
    if (wm == 0 && gseq == 0) return true;
    return false;
}

// Entity'nin son ag guncellemesi max_age saniyeden yeni mi?
// (PVS disindaki bayat slotlari eler; cl.time okunamazsa filtre uygulanmaz.)
inline bool player_net_fresh(uintptr_t hw, const uint8_t* ent, float max_age) {
    if (!hw || !ent) return false;
    using namespace sdk::offsets::hw;
    const float mt = *reinterpret_cast<const float*>(
                         ent + entity::curstate_msg_time);
    if (!(mt == mt) || mt <= 0.f || mt > 1.0e7f) return false;

    double ct = 0.0;
    __try {
        ct = *reinterpret_cast<const double*>(hw + RVA_CL_TIME);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
    if (!(ct > 1.0 && ct < 1.0e7)) return true;
    const double age = ct - (double)mt;
    if (age > (double)max_age) return false;
    if (age < -1.0) return false;
    return true;
}

// Oyuncunun son hâli en yeni paketten kaç saniye eski? Görüş alanımızdan çıkan
// oyuncu pakete konmaz; entity'si son hâliyle, canlıysa canlı olarak kalır.
inline float player_lag(uintptr_t hw, const uint8_t* ent) {
    using namespace sdk::offsets::hw;
    const double newest = *reinterpret_cast<const double*>(hw + RVA_CL_MTIME);
    const double now    = newest > 1.0 ? newest
                                       : *reinterpret_cast<const double*>(hw + RVA_CL_TIME);
    return static_cast<float>(
        now - *reinterpret_cast<const float*>(ent + entity::curstate_msg_time));
}

// Skor tablosundaki ölü işareti (ScoreAttrib).
inline bool scoreboard_dead(int idx) {
    using namespace sdk::offsets::client;
    static uintptr_t s_cl = 0;
    if (!s_cl) s_cl = reinterpret_cast<uintptr_t>(GetModuleHandleA("client.dll"));
    return s_cl && idx >= 1 && idx <= 32 &&
           *reinterpret_cast<const uint8_t*>(
               s_cl + RVA_PLAYER_DEAD_ARRAY + static_cast<size_t>(idx) * PLAYER_TEAM_STRIDE) != 0;
}

// Oyuncu ölü mü? Görüş alanımızın dışında ölenin entity'si canlı kalır, ölümünü
// yalnız skor tablosu bildirir. Tablo, oyuncu son pakette yoksa dinlenir: yeniden
// doğan oyuncu, işareti kalkmadan ~45 ms önce pakette canlı görünür.
inline bool player_dead(uintptr_t hw, int idx, const uint8_t* ent) {
    if (player_entity_dead(ent)) return true;
    if (idx < 1 || idx > 32) return false;
    // Öldüğü öğrenilen kopya, yerine yenisi gelene kadar ölüdür: tur başında
    // işaretler kalkar, kopya ise oyuncu görünene kadar eski yerinde kalır.
    static float s_dead_copy[33];
    const float copy = *reinterpret_cast<const float*>(
                           ent + sdk::offsets::hw::entity::curstate_msg_time);
    if (scoreboard_dead(idx) && player_lag(hw, ent) > 0.005f) s_dead_copy[idx] = copy;
    return copy > 0.f && copy == s_dead_copy[idx];
}

} // namespace sdk
