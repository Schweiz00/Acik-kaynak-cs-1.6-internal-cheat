# cs16-internal

Counter-Strike 1.6 (GoldSrc) için C++17 ile yazılmış, oyun içi menülü bir internal DLL. GoldSrc motorunun iç yapısını, kanca tekniklerini ve sunucu/istemci farklarını öğrenmek için geliştirildi.

> [!WARNING]
> Eğitim amaçlıdır; kendi sunucunuzda botlarla kullanın. VAC korumalı sunucularda kullanmak hesabınızın yasaklanmasına yol açabilir.

## Özellikler

| Bölüm | İçerik |
|---|---|
| LegitBot | FOV ve yumuşatma, hitbox seçimi, PSilent, geri tepme ve saçılma telafisi |
| Görsel | ESP, chams, görünürlüğe göre parlama, ayak sesi halkaları, bomba yörüngesi |
| Hareket | Bunnyhop, strafe yardımı |
| Dünya | Üçüncü şahıs kamera, duman, flash ve geri tepme efektlerini kapatma |
| Sunucu | `nospread.dll`: kendi sunucunuzda silah saçılmasını kapatan bağımsız yama |

## Gereksinimler

- Windows 10/11
- Visual Studio 2019 ya da üstü, "C++ ile masaüstü geliştirme" iş yükü
- CMake 3.21+ (Visual Studio ile gelir)
- Counter-Strike 1.6, Steam sürümü. Adresler sürüme bağlıdır: [`src/sdk/offsets.h`](src/sdk/offsets.h)

## Derleme

Visual Studio'nun *Developer PowerShell* penceresinde:

```powershell
cmake --preset win32
cmake --build --preset release
```

Çıktılar `build/bin/Release` klasörüne yazılır: `cs16.dll`, `nospread.dll`, `inject.exe`.

## Kullanım

Oyun açıkken:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\inject.ps1
```

| Tuş | İşlev |
|---|---|
| `INSERT` | Menüyü açar, kapatır |
| `F12` | DLL'i oyundan kaldırır |

Sunucu yaması için: `scripts\inject.ps1 -Dll nospread.dll -Process hlds.exe`

## Proje yapısı

```
src/
  core/       günlük, bellek ve kanca altyapısı
  sdk/        motor yapıları, adresler, iskelet ve oyuncu bilgisi
  hooks/      motor ve çizim kancaları
  features/   özelliklerin mantığı
  ui/         ImGui menüsü ve tema
server/       sunucu tarafı saçılma yaması
injector/     DLL yükleyici
scripts/      yardımcı betikler
third_party/  Dear ImGui, MinHook
```

## Kullanılan kütüphaneler

- [Dear ImGui](https://github.com/ocornut/imgui) 1.91.5 (MIT)
- [MinHook](https://github.com/TsudaKageyu/minhook) (BSD 2-Clause)

## Lisans

Telif Hakkı © 2026 Schweiz00. Tüm hakları saklıdır. Kod yalnızca incelenmesi için yayımlanmıştır; izinsiz kullanılamaz, kopyalanamaz, dağıtılamaz. Ayrıntılar: [LICENSE](LICENSE). `third_party/` içindeki kütüphaneler kendi lisanslarına tabidir.
