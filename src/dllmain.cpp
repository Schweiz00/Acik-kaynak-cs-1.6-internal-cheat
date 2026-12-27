// DLL girişi: günlük -> kancalar -> motor arayüzleri -> çizim. F12 kaldırır.
#include <windows.h>
#include "core/logger.h"
#include "core/hook.h"
#include "sdk/interfaces.h"
#include "sdk/offsets.h"
#include "hooks/hooks.h"

static HMODULE g_self = nullptr;
static HANDLE  g_thread = nullptr;

// client.dll yüklenip motor tabloyu doldurmadan kanca takılırsa orijinal
// işaretçi boş kalır.
static bool engine_ready() {
    const auto hw = reinterpret_cast<uintptr_t>(GetModuleHandleA("hw.dll"));
    return hw && GetModuleHandleA("opengl32.dll") && GetModuleHandleA("client.dll") &&
           *reinterpret_cast<void**>(hw + sdk::offsets::hw::RVA_CB_CL_CREATEMOVE);
}

// F12 yalnızca oyun penceresi öndeyken geçerli; başka programda basılınca
// DLL kalkmasın.
static bool unload_pressed() {
    if (!(GetAsyncKeyState(VK_F12) & 0x8000)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

static DWORD WINAPI main_thread(LPVOID) {
    core::log::init();
    core::log::info("cs16-internal attached, module=%p pid=%lu", g_self, GetCurrentProcessId());

    while (!engine_ready()) Sleep(100);
    core::log::info("hw.dll base = %p", GetModuleHandleA("hw.dll"));
    core::log::info("client.dll base = %p", GetModuleHandleA("client.dll"));

    if (!core::hook::init())        goto bail;
    if (!sdk::interfaces::init())   goto bail;
    if (!hooks::install())          goto bail;

    core::log::info("ready. INSERT to toggle menu, F12 to unload.");
    while (!unload_pressed()) Sleep(50);

bail:
    core::log::info("shutting down");
    hooks::remove();

    // UNLOAD YARISI: hook'lari geri taktik ama render/input thread'i su an
    // bizim fonksiyonumuzun ICINDE olabilir. Hemen FreeLibrary edersek
    // return adresi haritadan kalkmis olur -> crash. Kisa bir bekleme,
    // ucusta olan cagrilarin bizim koddan cikmasina izin verir.
    Sleep(250);
    sdk::interfaces::shutdown();
    core::hook::shutdown();
    core::log::shutdown();
    FreeLibraryAndExitThread(g_self, 0);
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = mod;
        DisableThreadLibraryCalls(mod);
        g_thread = CreateThread(nullptr, 0, main_thread, nullptr, 0, nullptr);
        if (g_thread) CloseHandle(g_thread);
    }
    return TRUE;
}
