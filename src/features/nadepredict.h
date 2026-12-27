#pragma once
// =========================================================================
//  EL BOMBASI YORUNGE TAHMINI
//
//  Iki mod:
//    1) ONIZLEME  — "simdi atsam nereye duser": HL/CS'in ThrowGrenade
//       formulu ile baslangic hizini uretip ileri simule eder.
//    2) CANLI      — havadaki bombalarin inis noktasi: entity'nin
//       curstate.velocity'sinden (yoksa origin farkindan) devam ettirir.
//
//  Fizik: MOVETYPE_BOUNCE.
//    ivme    = -800 * pev->gravity   (HE 0.55, flash ve duman 0.5)
//    carpma  = PM_TraceLine, sonra GoldSrc ClipVelocity:
//                backoff = dot(v, n) * (2 - friction)
//                v      -= n * backoff
//
//  DOGRULUK: ILK CARPMA NOKTASI kesindir — saf balistik + tek trace, hicbir
//  sekme modeline bagli degil. Sonraki sekmeler yaklasiktir (restitution ve
//  yuzey surtunmesi tam modellenmiyor), bu yuzden daha sonik cizilir.
// =========================================================================
#include <cstdint>

namespace features::nadepredict {

static constexpr int MAX_PTS   = 64;
static constexpr int MAX_PATHS = 6;

enum Kind { K_PREVIEW = 0, K_HE, K_FLASH, K_SMOKE, K_OTHER };

struct Path {
    float pts[MAX_PTS][3];
    int   n;
    int   first_hit;   // pts icindeki ilk carpma indeksi (-1 = carpma yok)
    float land[3];     // simulasyonun bittigi yer
    bool  has_land;
    int   kind;
};

void update(uintptr_t hw, double now);

int         count();
const Path& get(int i);

void reset();

} // namespace features::nadepredict
