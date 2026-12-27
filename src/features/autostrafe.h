#pragma once
// =========================================================================
//  Otomatik strafe — bunny sırasında havadaki her karede hızı artırır.
//
//  Jump Stats, UQ JumpStats ve HNS-JumpStats aynı hesabı yapar:
//      SYNC = hızı bir önceki kareden yüksek olan kareler / havadaki kareler
//  Gidiş yönünü oyuncunun tuşları belirler: komut kendi hâlinde yönü ne kadar
//  çevirecekse o kadar çevrilir. Tuş o karede zaten hız kazandırıyorsa komuta
//  dokunulmaz; kazandırmıyorsa yalnız forwardmove/sidemove düzeltilir, hız kaybı
//  silinir. Bakış açısı ve tuşlar hiçbir zaman değişmez.
// =========================================================================
#include <cstdint>

namespace features::autostrafe {

// Komuttan önceki hareket durumu (istemcinin son tahmini).
struct State {
    uint64_t server = 0;       // bağlı sunucu; değişince öğrenilen unutulur
    float vel[3]    = {};
    float maxspeed  = 0.f;     // silaha göre sınır
    float airaccel  = 0.f;     // sv_airaccelerate
    float friction  = 1.f;
    float gravity   = 800.f;
    float punch_yaw = 0.f;     // PM, hareket yönüne geri tepmeyi de ekler
    bool  on_ground = false;
    bool  ducked    = false;
    bool  walking   = false;   // yürüme modu ve suyun dışında
};

struct Cmd {
    // Oyuncunun bakışı ve tuşları (nişan kodu karışmadan önce).
    float  view_yaw = 0.f;
    float  key_fwd  = 0.f, key_side = 0.f;
    // Sunucuya gidecek komut.
    float  yaw      = 0.f;
    float* forward  = nullptr;
    float* side     = nullptr;
};

// Hareketle ilgili her şeyi unutur; sunucu hakkında öğrenilen kalır.
void reset();

// frametime: motorun kare süresi (saniye).
// jump_held: oyuncu zıplama tuşunu tutuyor.
// jump_now : bu komut yerden zıplatacak.
// assist   : false ise komuta dokunulmaz, yalnız sunucu tanınır.
void tick(const State& st, float frametime, bool jump_held, bool jump_now,
          bool assist, const Cmd& cmd);

// Sunucu 1,2 kat üstü hızla zıplamayı kesmiyor (görülerek öğrenilir).
bool server_keeps_speed();

} // namespace features::autostrafe
