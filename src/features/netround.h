#pragma once
// =========================================================================
//  Hareket tahminini sunucuyla birebir tutar.
//
//  Sunucu konumu 1/128, hızı 1/8, yerçekimi çarpanını 1/32 birime yuvarlayıp
//  gönderir. Oyun her pakette tahmine bu yuvarlak değerden yeniden başladığı için
//  yere değme anı bazen bir komut kayar: o komut yerde geçer, hızın ~%12'si gider.
//
//  İki taraf aynı komutları aynı kodla işler. Kendi yuvarlanmamış tahminimiz
//  gelen değerle yuvarlama payı içinde uyuşuyorsa gerçek değer odur. Konum ve hız
//  düzeltmesi yuvarlama payını hiçbir zaman aşmaz; sunucuya bir şey gönderilmez.
// =========================================================================

namespace features::netround {

struct State {
    float origin[3]   = {};
    float velocity[3] = {};
    float stamina     = 0.f;     // fuser2: zıpladıktan sonraki yavaşlatma sayacı
    bool  on_ground   = false;
    bool  free_fall   = false;   // havada, yürüme modunda, suyun dışında
};

void reset();

// Oyunun `seq` numaralı komuttan sonraki tahmini. msec: o komutun süresi.
// Oyun o komutu tahmin etmediyse predicted boştur.
void remember(int seq, int msec, const State* predicted);

// `seq` numaralı komuttan sonraki durum sunucudan geldi; yuvarlaması geri açılır.
// gravity: sunucunun bildirdiği çarpan. Döndürülen: tahminde kullanılacak çarpan.
float refine(int seq, State& received, float gravity, float sv_gravity);

// `seq` numaralı komutla yere değildi: sunucu da kesin aynı komutta mı değdi?
bool sure_landing(int seq);

} // namespace features::netround
