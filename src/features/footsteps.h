#pragma once
// =========================================================================
//  AYAK SESI HALKALARI
//
//  Kosan oyuncunun ayagina, yerde genisleyip solan bir halka birakir.
//
//  NEDEN SES HOOK'U YOK: CS 1.6'da ayak sesleri sunucudan gelen event'lerle
//  calinir; onlari yakalamak icin yeni bir hook noktasi bulmak gerekirdi.
//  Ama bize gereken bilgi ZATEN elimizde: cl_entities icindeki her oyuncunun
//  interpolasyonlu origin'i her karede guncelleniyor. Hizi origin farkindan
//  turetirsek ses sistemine hic dokunmadan ayni sonucu elde ederiz —
//  ustelik duvar arkasindaki oyuncular icin de calisir (ag uzerinden
//  geldikleri surece).
//
//  Dogruluk notu: oyuncu PVS disinda kalirsa ag guncellemesi gelmez, bu
//  yuzden halka da cikmaz. Bu zaten sesin de duyulmadigi mesafedir.
// =========================================================================
#include <cstdint>

namespace features::footsteps {

struct Ring {
    float pos[3];    // dunya koordinati (ayak hizasi)
    float age01;     // 0 = yeni dogdu, 1 = sonmek uzere
    int   team;      // 1 = T, 2 = CT
};

// Her karede bir kez cagrilir: hizlari gunceller, yeni halkalari uretir,
// omru dolanlari atar.
void update(uintptr_t hw, double now);

// Cizim icin.
int         count();
const Ring& get(int i);

// Harita degisimi / baglanti kopmasi.
void reset();

} // namespace features::footsteps
