#pragma once
// =========================================================================
//  Oyuncu bilgisi önbelleği.
//
//  NEDEN: pfnGetPlayerInfo motor çağrısıdır. Eskiden ESP her frame 32 slot
//  için, aimbot da her tick her entity için çağırıyordu → 200 fps'te
//  saniyede ~12000 motor çağrısı. İsim/model ise sadece bağlanma, takım
//  değiştirme ve harita geçişinde değişir.
//
//  ÇÖZÜM: slot başına ~4 Hz yenileme + frame başına sabit çağrı bütçesi.
//  Böylece kare süresi tahmin edilebilir kalır, ani sıçrama olmaz.
// =========================================================================
#include <cstdint>

namespace sdk { namespace pinfo {

struct Info {
    char     name[48];
    int      team;    // 0 = bilinmiyor, 1 = T, 2 = CT
    bool     valid;
    unsigned gen;     // içerik her değiştiğinde artar — etiket yeniden
                      // kurmayı buna bakarak yapabilirsin (frame başına
                      // strcmp etmeye gerek kalmaz)
};

// Önbellekten döner; gerekiyorsa (ve bütçe varsa) motordan tazeler.
const Info& get(uintptr_t hw, int idx);

// Süzgeçlerde ortak kural. Özel modlarda sunucu takım bildirmeyebilir: takımı
// bilinmeyen oyuncu, ancak bizimki de bilinmiyorsa düşman sayılır (herkes tek);
// bizimki belliyse takım arkadaşı olma ihtimaline karşı sayılmaz.
inline bool is_enemy(int local_team, int team) {
    return team ? team != local_team : local_team == 0;
}

// Her frame bir kez: zaman damgasını ilerletir, bütçeyi tazeler.
void begin_frame(double now_sec);

// Harita / bağlantı değişti → her şeyi unut.
void reset();

}} // namespace sdk::pinfo
