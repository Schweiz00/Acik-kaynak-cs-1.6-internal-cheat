// =========================================================================
//  BAN / KICK YAZISI  —  sunucudan gelen ban ve kick yazılarını göstermeme.
//
//  Yalnızca ekrandaki yazıyı atlar: bağlantıyı sunucu keser, o değişmez.
//  Ortak yazı işlevleri yerine sunucu mesajını işleyen dört işlevin kendi
//  çağrı komutları (E8 rel32) yönlendirilir; motorun öteki yazıları etkilenmez.
//  Pencere yazısı atlanınca motor hata bayrağını kurmaz ve bağlantı
//  penceresini hatasız kapanmış gibi kapatır (hw+7750).
// =========================================================================
#include "../core/logger.h"
#include "../core/memory.h"
#include "../features/cheats.h"

#include <windows.h>
#include <cstdint>
#include <cstring>

namespace hooks::banmsg {

constexpr uintptr_t RVA_CON_PRINTF  = 0x2CB70;
constexpr uintptr_t RVA_EXPLAIN     = 0x29A70;   // COM_ExplainDisconnection
constexpr uintptr_t RVA_EXPLAIN_EXT = 0x29AE0;   // sunucunun yazdığı neden

using Fn_Printf  = void(__cdecl*)(const char*, ...);
using Fn_Explain = void(__cdecl*)(int, const char*, ...);

static Fn_Printf  o_printf      = nullptr;
static Fn_Explain o_explain     = nullptr;
static Fn_Explain o_explain_ext = nullptr;

static bool is_ban_text(const char* s) {
    if (!s) return false;
    for (; *s; ++s)
        if (!_strnicmp(s, "banned", 6) || !_strnicmp(s, "kicked", 6)) return true;
    return false;
}

static void __cdecl hk_print(const char* fmt, const char* text) {
    if (cheats::g.hide_ban_msg && is_ban_text(text)) return;
    o_printf(fmt, text);
}

// Bağlanırken gelen ret: parola yanlış ya da sunucu dolu gibi nedenler kalır.
// Motor sunucunun metnini biçim dizgisi olarak veriyor; "%s" ile geçirilir.
static void __cdecl hk_reject(int print, const char* text) {
    if (cheats::g.hide_ban_msg && is_ban_text(text)) return;
    o_explain(print, "%s", text);
}

// Oyundayken atılma: kick nedeni eklentiye göre her şey olabilir, hepsi gizlenir.
static void __cdecl hk_dropped(int print, const char* text) {
    if (!cheats::g.hide_ban_msg) o_explain(print, "%s", text);
}
static void __cdecl hk_dropped_ext(int print, const char* text) {
    if (!cheats::g.hide_ban_msg) o_explain_ext(print, "%s", text);
}

struct Site { uintptr_t rva, target; void* detour; bool on; };
static Site g_sites[] = {
    { 0x168F9, RVA_CON_PRINTF,  reinterpret_cast<void*>(hk_print),       false }, // bağlantısız 'l'
    { 0x1DC6B, RVA_CON_PRINTF,  reinterpret_cast<void*>(hk_print),       false }, // svc_print
    { 0x16A94, RVA_EXPLAIN,     reinterpret_cast<void*>(hk_reject),      false }, // bağlantısız '9'
    { 0x1DA60, RVA_EXPLAIN,     reinterpret_cast<void*>(hk_dropped),     false }, // svc_disconnect
    { 0x1DA68, RVA_EXPLAIN_EXT, reinterpret_cast<void*>(hk_dropped_ext), false },
    { 0x1DBC0, RVA_EXPLAIN,     reinterpret_cast<void*>(hk_dropped),     false }, // nedensiz
};

static bool redirect(uintptr_t call, uintptr_t to) {
    DWORD old;
    void* rel = reinterpret_cast<void*>(call + 1);
    if (!VirtualProtect(rel, 4, PAGE_EXECUTE_READWRITE, &old)) return false;
    InterlockedExchange(static_cast<volatile LONG*>(rel), static_cast<LONG>(to - (call + 5)));
    VirtualProtect(rel, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), rel, 4);
    return true;
}

void remove() {
    const uintptr_t hw = core::mem::module_base("hw.dll");
    if (!hw) return;
    for (Site& s : g_sites)
        if (s.on && redirect(hw + s.rva, hw + s.target)) s.on = false;
}

bool install() {
    uintptr_t hw = 0; size_t size = 0;
    if (!core::mem::module_range("hw.dll", hw, size) || size < 0x30000) {
        core::log::err("banmsg: hw.dll yok ya da beklenen surum degil");
        return false;
    }
    for (const Site& s : g_sites) {
        if (s.on) continue;
        const uintptr_t at = hw + s.rva;
        if (*reinterpret_cast<const uint8_t*>(at) != 0xE8 ||
            core::mem::resolve_rel32(at) != hw + s.target) {
            core::log::err("banmsg: hw+%X beklenen gibi degil, dokunulmadi", (unsigned)s.rva);
            return false;
        }
    }
    o_printf      = reinterpret_cast<Fn_Printf>(hw + RVA_CON_PRINTF);
    o_explain     = reinterpret_cast<Fn_Explain>(hw + RVA_EXPLAIN);
    o_explain_ext = reinterpret_cast<Fn_Explain>(hw + RVA_EXPLAIN_EXT);
    for (Site& s : g_sites) {
        if (s.on) continue;
        if (!redirect(hw + s.rva, reinterpret_cast<uintptr_t>(s.detour))) {
            core::log::err("banmsg: hw+%X yazilamadi", (unsigned)s.rva);
            remove();
            return false;
        }
        s.on = true;
    }
    core::log::info("banmsg: ban/kick yazilari hooked");
    return true;
}

} // namespace hooks::banmsg
