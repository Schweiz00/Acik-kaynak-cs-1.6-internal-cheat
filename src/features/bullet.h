#pragma once
#include <cstdint>

// =========================================================================
//  Merminin sunucuda nereye gideceği.
//
//  Sunucu mermiyi komut açısı + geri tepme yönüne, silahın saçılması kadar
//  kaydırarak atar. İkisi de hesaplanabilir:
//    saçılma     : yönü komutun sıra numarasından, genişliği silahın
//                  durumundan (atış sayısı, hız, yerde/havada, çömelme) çıkar.
//    geri tepme  : oyun bunu tahmin etmez; cl.punchangle son paketteki değerde
//                  kalır, ping kadar eskidir. Burada her komutla ilerletilir.
//
//  Oyunun durumuna yazılmaz, yalnız okunur.
// =========================================================================
namespace features::bullet {

// Oyun bir komutu tahmin edince (HUD_PostRunCmd). from, to: local_state_t.
// first: from sunucudan gelen durum, tahmin buradan başlıyor.
void note(const uint8_t* from, const uint8_t* to, const uint8_t* cmd,
          double time, int seq, bool first);

// Bu komuttaki geri tepme (sunucunun mermide kullanacağı değer).
bool punch_for(int seq, float dt, float out[2]);

struct Shot {
    bool  known    = false;   // silah tanınıyor, tahmin güncel
    bool  possible = false;   // tetik çekiliyse bu komutta mermi çıkabilir
    bool  sure     = false;   // kesin çıkar
    bool  loose    = false;   // tetiğe bakmadan çıkabilir: üçlü atışın kalanı ya da
                              // sunucunun daha yapmadığı önceki atış
    bool  soon     = false;   // tahmin kısa süreliğine durdu, silah o arada hazır:
                              // mermi tahmin sürünce hesaplanabilecek
    bool  semi     = false;   // tabanca: tetik bırakılmadan yeniden ateş etmez
    bool  eye_ok   = false;   // eye geçerli (silah tanınmasa da)
    float eye[3]   = {};      // sunucunun bu komutta kullanacağı göz konumu
    float punch[2] = {};
    float x = 0.f, y = 0.f;   // saçılmanın yönü: sağa, yukarı
    float width = 0.f;        // saçılmanın genişliği, en olası değer
    float lo = 0.f, hi = 0.f; // alabileceği en küçük ve en büyük değer
    float side = 0.f;         // namlunun sağa kayması (çift Elite)
};

// Gönderilmek üzere olan komut için. moving: hareket tuşu basılı.
Shot next(int seq, float dt, uint16_t buttons, bool moving);

void reset();

// Sunucudan çıkıldı: bir sonrakinin oyun kodu başka olabilir.
void forget_server();

} // namespace features::bullet
