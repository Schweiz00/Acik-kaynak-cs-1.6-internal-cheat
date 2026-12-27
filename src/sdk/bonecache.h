#pragma once
#include <cstdint>

// =========================================================================
//  GERÇEK HITBOX ÖNBELLEĞİ  (ragebot kemik hedefi)
//
//  NEDEN: eski aim noktaları "origin + sabit Z" tahminiydi (HBOX_Z[] =
//  {28,12,0,-24}). Bu, oyuncu animasyonundan tamamen bağımsızdır: eğilen,
//  zıplayan, merdiven tırmanan, ölüm animasyonundaki oyuncuda kafa o Z'de
//  DEĞİLDİR. Gerçek kafa noktası modelin studio hitbox'ı + canlı bone
//  matrisinden gelir.
//
//  DOĞRULAMA (tahmin yok, hepsi ölçüldü):
//
//   1) hw.dll sub_1D880B0  (R_StudioGetBoneTransform)
//        return &dword_278EC40;        → bonetransform = hw + 0xA8EC40
//
//   2) hw.dll sub_1D82A50  (R_StudioSetupBones) decompile:
//        v25 = pstudiohdr + pstudiohdr[36]    → boneindex @ +144
//        loop bound pstudiohdr[35]            → numbones  @ +140
//        bone stride 112 (v35 += 28 DWORD)    → mstudiobone_t = 112 B
//        ConcatTransforms(&dword_278EC40[12 * parent], ...)
//                                             → bone stride 48 B = float[3][4]
//
//   3) hw.dll sub_1D63240  (ConcatTransforms) decompile:
//        a3[3] = a1[0]*a2[3] + a1[1]*a2[7] + a1[2]*a2[11] + a1[3]
//        → ROW-MAJOR float[3][4], translasyon index 3 / 7 / 11
//
//   4) cstrike/models/player/*/*.mdl  (9 modelin HEPSİ parse edildi):
//        +140 numbones    = 53..55
//        +156 numhitboxes = 21          ← hepsinde
//        +160 hitboxindex = 6380        (dosya içinde, sınır kontrolü OK)
//        mstudiobbox_t: bone@0 group@4 bbmin@8 bbmax@20, stride 32
//        group==1 (HITGROUP_HEAD) kutu sayısı = 1, bone = 7 "Bip01 Head"
//        → 9/9 modelde aynı
//
//  SINIR: bone matrisleri yalnızca oyuncu O KARE ÇİZİLDİĞİNDE tazedir
//  (StudioDrawPlayer çağrılır). PVS/frustum dışındaki düşman çizilmez →
//  kemik verisi bayatlar. O durumda ragebot otomatik olarak eski
//  origin+Z tahminine düşer (bkz. cl_createmove.cpp).
// =========================================================================

namespace sdk::bones {

// Aim noktası slotları — cheats::g.*_hitbox ile BİREBİR aynı sıra.
// Nokta kutunun merkezidir; kafada merkezin üstündedir (bkz. HEAD_UP).
enum Slot { S_HEAD = 0, S_CHEST = 1, S_STOMACH = 2, S_LEGS = 3, S_COUNT = 4 };

// Görünürlük noktaları: modelin bütün hitbox merkezleri + kafanın 6 kenarı.
constexpr int MAX_BODY = 48;

struct Entry {
    float  time = 0.f;              // cl.time — bu veri hangi an yazıldı
    uint8_t mask = 0;               // bit k = slot k geçerli
    float  pt[S_COUNT][3] = {};     // dünya koordinatı aim noktaları
    int    n_body = 0;
    float  body[MAX_BODY][3] = {};
};

// StudioSetupBones döndükten hemen SONRA çağrılır (bone'lar taze; player
// silahı için çalışan StudioMergeBones henüz diziyi ezmedi).
void capture(uintptr_t hw, int idx);

// idx için önbellek; veri max_age saniyeden eskiyse nullptr.
const Entry* get(uintptr_t hw, int idx, float max_age);

// Aynı noktaların sunucudaki iskelette yeri, oyuncunun konumuna (origin) göre.
struct Hit {
    float   time = 0.f;             // hangi paket (msg_time)
    uint8_t mask = 0;
    float   off[S_COUNT][3] = {};
};

// Kemikler sunucudaki duruşa göre kurulduktan sonra çağrılır. turn: sunucudaki
// gövde yönünün, kemiklerin kurulduğu yönden farkı (derece).
void capture_hit(uintptr_t hw, int idx, float turn);

// Bu paketin duruşu daha alınmadı mı?
bool needs_hit(uintptr_t hw, int idx);

// Son paketlerden kalan duruş; yoksa nullptr.
const Hit* hit(uintptr_t hw, int idx);

// Teşhis sayaçları (menü → Aimbot/Debug)
extern int g_captures;       // başarılı yakalama
extern int g_rejects;        // studiohdr doğrulaması başarısız
extern int g_bone_hits;      // ragebot gerçek hitbox kullandı
extern int g_bone_miss;      // bayat/yok → origin+Z tahminine düştü

} // namespace sdk::bones
