#pragma once

// =========================================================================
//  No-spread — mp.dll (server) FireBullets3 weapon spread patch.
//
//  Her frame tick() çağrılır. cheats::g.no_spread açıkken, listen-server'ın
//  mp.dll'i process'e yüklüyse FireBullets3 içindeki spread çarpımını
//  sıfırlar (tüm silahlar, her mesafe tam isabet). Kapatılınca geri alır.
//  Map değişiminde mp.dll yeniden yüklenirse otomatik re-patch eder.
// =========================================================================
namespace features::nospread {
    void tick();
}
