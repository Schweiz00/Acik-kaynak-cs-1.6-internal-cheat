// =========================================================================
//  No-spread — mp.dll FireBullets3 weapon spread'ini runtime'da sıfırlar.
//
//  Teknik: FireBullets3 (sub_100725E0) gaussian spread faktörlerini flSpread
//  (arg_1C = [esp+0x100]) ile iki yerde çarpar:
//      0x100727FA  fmul dword [esp+0x100]
//      0x10072823  fmul dword [esp+0x100]
//  (Eski 0x725FA/0x72623 değerleri 0x200 eksikti → yama uygulanmıyordu.)
//  Her ikisini de `fsub st,st(0)` (st=0) + nop ile değiştiririz → spread 0.
//  Sonuç: mermi yönü = saf vecDirShooting (nişan alınan nokta), mesafeden
//  bağımsız, tüm hitscan silahlar için.
//
//  Güvenlik: sadece beklenen imza (SPREAD_ORIG) varsa patch'ler; farklı bir
//  mp.dll sürümünde byte'lar uyuşmazsa hiçbir şey yazmaz (bozmaz).
// =========================================================================
#include "nospread.h"
#include "cheats.h"
#include "../sdk/offsets.h"
#include "../core/logger.h"

#include <windows.h>
#include <cstring>
#include <cstdint>

namespace features::nospread {

using namespace sdk::offsets::mp;

// En son patch'lediğimiz mp.dll base'i (log/revert için).
static uintptr_t g_patched_base = 0;

// Tek 7-byte noktayı yazar.
//   want_patch=true  → spread'i sıfırla (SPREAD_PATCH)
//   want_patch=false → orjinale döndür  (SPREAD_ORIG)
// Yalnızca hedef, beklenen kaynak dizisindeyse dokunur; aksi halde false.
static bool write_site(uintptr_t addr, bool want_patch) {
    auto* p = reinterpret_cast<unsigned char*>(addr);
    const unsigned char* src = want_patch ? SPREAD_PATCH : SPREAD_ORIG;
    const unsigned char* from = want_patch ? SPREAD_ORIG  : SPREAD_PATCH;

    if (std::memcmp(p, src, 7) == 0) return true;      // zaten istenen durumda
    if (std::memcmp(p, from, 7) != 0) return false;    // beklenmeyen byte → dokunma

    DWORD old;
    if (!VirtualProtect(p, 7, PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(p, src, 7);
    VirtualProtect(p, 7, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 7);
    return true;
}

static bool apply(uintptr_t base, bool want_patch) {
    bool a = write_site(base + RVA_FIREBULLETS3_SPREAD_Y, want_patch);
    bool b = write_site(base + RVA_FIREBULLETS3_SPREAD_X, want_patch);
    return a && b;
}

void tick() {
    using cheats::g;

    // GetModuleHandle her karede loader kilidine giriyordu. mp.dll harita
    // degisiminde yuklenip kalkabildigi icin tamamen onbellege alamayiz;
    // bunun yerine ~0.5 saniyede bir yeniden sorguluyoruz.
    static uintptr_t s_base = 0;
    static DWORD     s_next = 0;
    DWORD now = GetTickCount();
    if (static_cast<LONG>(now - s_next) >= 0) {
        s_next = now + 500;
        s_base = reinterpret_cast<uintptr_t>(GetModuleHandleA("mp.dll"));
    }
    uintptr_t base = s_base;

    if (g.no_spread) {
        if (!base) { g_patched_base = 0; return; }  // listen-server host değil

        // Her frame yeniden uygula: zaten patch'liyse write_site no-op döner,
        // map değişiminde mp.dll reload olursa otomatik re-patch eder.
        if (apply(base, true)) {
            if (base != g_patched_base) {
                core::log::info("no_spread: mp.dll FireBullets3 spread sifirlandi (base=%p)", (void*)base);
                g_patched_base = base;
            }
        } else if (base != g_patched_base) {
            core::log::err("no_spread: patch basarisiz - imza uyusmadi (base=%p)", (void*)base);
            g_patched_base = 0;
        }
    } else {
        if (base && g_patched_base == base) {
            apply(base, false);
            core::log::info("no_spread: mp.dll patch geri alindi");
        }
        g_patched_base = 0;
    }
}

} // namespace features::nospread
