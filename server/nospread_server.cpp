// =========================================================================
//  nospread.dll — BAĞIMSIZ SUNUCU TARAFI weapon-spread yaması.
//
//  NEDEN AYRI BİR DLL?
//    Weapon spread mp.dll (sunucu oyun mantığı) içindeki FireBullets3'te
//    hesaplanır ve SUNUCU-YETKİLİDİR. Uzak sunucuya bağlı bir client'tan
//    kapatılamaz — yamanın sunucuyu ÇALIŞTIRAN makinede olması şart.
//
//    Ana cs16.dll bunu yapıyor ama hw.dll + opengl32 bekliyor (ESP/aim için),
//    dedicated server'da (hlds.exe) bunlar yok → hiç devreye girmiyor.
//    Bu DLL yalnızca mp.dll'e bakar; hem hl.exe (listen server) hem
//    hlds.exe (dedicated) içinde çalışır.
//
//  YAMA (canlı IDA analiziyle doğrulandı, mp.dll md5 cda621ac04caef6eb083c0f1e828049a):
//    FireBullets3 = sub_100725E0. Gaussian saçılma faktörleri flSpread
//    (arg_1C = [esp+0x100]) ile iki yerde çarpılır:
//      +0x727FA  fmul dword [esp+0x100]   (abs 0x100727FA)
//      +0x72823  fmul dword [esp+0x100]   (abs 0x10072823)
//    NOT: Eski +0x725FA/+0x72623 değerleri 0x200 eksikti; imza uyuşmadığı
//    için yama hiç uygulanmıyordu. Doğrusu yukarıdaki adreslerdir.
//    Her ikisi `fsub st,st(0)` (st=0) + nop ile değiştirilir → spread 0,
//    mermi yönü = saf vecDirShooting. Tüm hitscan silahlar, her mesafe.
//
//  GÜVENLİK: yalnızca beklenen imza varsa yazar. Farklı mp.dll sürümünde
//  hiçbir şeye dokunmaz (bozmaz), log'a yazıp geçer.
//  Map değişiminde mp.dll yeniden yüklenirse otomatik re-patch eder.
//
//  KULLANIM (sunucu makinesinde):
//      inject.exe <tam\yol\nospread.dll> hlds.exe
//      inject.exe <tam\yol\nospread.dll> hl.exe
//  Log: %TEMP%\cs16_nospread_server.log
// =========================================================================
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstring>

namespace {

// mp.dll içindeki iki fmul noktası (image base 0x10000000 referanslı RVA)
constexpr uintptr_t RVA_SPREAD_Y = 0x727FA;
constexpr uintptr_t RVA_SPREAD_X = 0x72823;

// fmul dword ptr [esp+100h]
const unsigned char ORIG[7]  = { 0xD8, 0x8C, 0x24, 0x00, 0x01, 0x00, 0x00 };
// fsub st,st(0) ; nop*5   → st(0) = st(0)-st(0) = 0 (FPU stack derinliği aynı)
const unsigned char PATCH[7] = { 0xD8, 0xE0, 0x90, 0x90, 0x90, 0x90, 0x90 };

HMODULE g_self = nullptr;
FILE*   g_log  = nullptr;

void log_line(const char* fmt, ...) {
    if (!g_log) return;
    va_list a;
    va_start(a, fmt);
    vfprintf(g_log, fmt, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);
}

// Tek 7-byte noktayı yamalar. Zaten yamalıysa true, imza uymuyorsa false.
bool write_site(uintptr_t addr) {
    auto* p = reinterpret_cast<unsigned char*>(addr);
    if (std::memcmp(p, PATCH, 7) == 0) return true;   // zaten yamalı
    if (std::memcmp(p, ORIG,  7) != 0) return false;  // beklenmeyen byte → dokunma

    DWORD old;
    if (!VirtualProtect(p, 7, PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(p, PATCH, 7);
    VirtualProtect(p, 7, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 7);
    return true;
}

DWORD WINAPI worker(LPVOID) {
    char path[MAX_PATH] = {};
    GetTempPathA(MAX_PATH, path);
    strncat_s(path, MAX_PATH, "cs16_nospread_server.log", _TRUNCATE);
    fopen_s(&g_log, path, "w");

    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    log_line("nospread server patcher yuklendi — pid=%lu exe=%s", GetCurrentProcessId(), exe);
    log_line("mp.dll bekleniyor...");

    uintptr_t reported = 0;   // son rapor edilen mp.dll base'i

    for (;;) {
        uintptr_t mp = reinterpret_cast<uintptr_t>(GetModuleHandleA("mp.dll"));
        if (!mp) {
            reported = 0;
        } else {
            bool a = write_site(mp + RVA_SPREAD_Y);
            bool b = write_site(mp + RVA_SPREAD_X);
            if (mp != reported) {
                if (a && b)
                    log_line("mp.dll @ %p  ->  FireBullets3 spread SIFIRLANDI", (void*)mp);
                else
                    log_line("mp.dll @ %p  ->  imza uyusmadi, YAMA YAPILMADI (y=%d x=%d) "
                             "— mp.dll surumu farkli olabilir", (void*)mp, (int)a, (int)b);
                reported = mp;
            }
        }
        Sleep(1000);   // map degisiminde mp.dll reload olursa yeniden yamalar
    }
}

} // namespace

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = mod;
        DisableThreadLibraryCalls(mod);
        HANDLE t = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
