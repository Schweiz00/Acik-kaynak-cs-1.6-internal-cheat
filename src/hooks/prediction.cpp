// =========================================================================
//  Oyunun hareket tahminini sunucuya uydurur. Yalnız bu bilgisayardaki tahmine
//  dokunur; sunucuya giden komut değişmez. Bunny kapalıyken yalnız 4. madde çalışır.
//
//  Paket gelince motor (hw+12860) yerel oyuncu için sırayla şunları çağırır, sonra
//  bekleyen komutları bu durumdan başlayarak yeniden yürütür (hw+200F0):
//
//   1) HUD_TxferLocalOverrides(entity_state_t*, clientdata_t*)   cldll yuva 27
//      Konumu clientdata'dan kopyalar. Öncesinde yuvarlama geri açılır.
//   2) HUD_ProcessPlayerState(hedef, kaynak)                     cldll yuva 28
//      Yerçekimi çarpanını hedefe kopyalar. Sonrasında çarpan düzeltilir; kaynak
//      sonraki paketlerin delta tabanı olduğu için ona yazılmaz.
//
//   3) PM_Jump (client.dll+61930)
//      Oyun, 1,2 kat üstü hızla zıplarken hızı 0,96 kata indirir. Bazı sunucular
//      bunu yapmaz; oyunun tahmini yine de yaptığı için görüntü her inişte geri
//      çekilir. Karşılaştırmanın atlaması (7B jnp) EB (jmp) yapılınca kesmez.
//
//   4) HUD_PostRunCmd(from, to, cmd, ilk mi, süre, sıra)          cldll yuva 25
//      Her komuttan sonra çağrılır. Silahın durumu features/bullet'a okutulur,
//      değiştirilmez.
// =========================================================================
#include "prediction.h"
#include "../core/logger.h"
#include "../core/memory.h"
#include "../features/bullet.h"
#include "../features/cheats.h"
#include "../features/netround.h"
#include "../sdk/offsets.h"

#include <windows.h>
#include <cstring>

namespace hooks::prediction {
namespace {

using Fn_Txfer   = void(__cdecl*)(uint8_t* state, uint8_t* client);
using Fn_Process = void(__cdecl*)(uint8_t* dst, const uint8_t* src);
using Fn_PostRun = void(__cdecl*)(uint8_t* from, uint8_t* to, uint8_t* cmd, int run, double time, uint32_t seq);

// clientdata_t
constexpr int CD_ORIGIN = 0x00, CD_VELOCITY = 0x0C, CD_FLAGS = 0x28, CD_WATER = 0x2C,
              CD_FUSER2 = 0x1A0;
// entity_state_t
constexpr int ENT_NUMBER = 0x04, ENT_MOVETYPE = 0x58, ENT_GRAVITY = 0xA0;
// playermove_t
constexpr int PM_ORIGIN = 0x38, PM_VELOCITY = 0x5C, PM_MOVETYPE = 0xDC, PM_ONGROUND = 0xE0,
              PM_WATER = 0xE4, PM_FUSER2 = 0x210, PM_MOVEVARS = 0x4F4F0;

constexpr int FL_ONGROUND = 1 << 9, MOVETYPE_WALK = 3;

// PM_Jump'taki karşılaştırma ve ondan okunan 0.0f
constexpr uintptr_t RVA_JUMP_CUT = 0x61B34, RVA_ZERO = 0xC4224;
constexpr int       CUT_BRANCH   = 15;
constexpr uint8_t   JNP = 0x7B, JMP = 0xEB;

uintptr_t  g_hw = 0;
void**     g_txfer_slot = nullptr;
void**     g_process_slot = nullptr;
void**     g_post_slot = nullptr;
Fn_Txfer   o_Txfer = nullptr;
Fn_Process o_Process = nullptr;
Fn_PostRun o_PostRun = nullptr;
uint8_t*   g_cut = nullptr;
bool       g_keep = false;
float      g_gravity = 0.f;        // tahminde kullanılacak çarpan
bool       g_have_gravity = false;

template <class T> T at(const void* p, int off)
{
    T v;
    memcpy(&v, static_cast<const uint8_t*>(p) + off, sizeof(T));
    return v;
}

int  engine_int(uintptr_t rva) { return *reinterpret_cast<const int*>(g_hw + rva); }
const uint8_t* pmove() { return *reinterpret_cast<const uint8_t* const*>(g_hw + sdk::offsets::hw::RVA_PMOVE_PTR); }

void __cdecl hk_Txfer(uint8_t* state, uint8_t* client)
{
    const uint8_t* pm = cheats::g.bhop ? pmove() : nullptr;
    const float* vars = pm ? at<const float*>(pm, PM_MOVEVARS) : nullptr;
    if (vars) {
        features::netround::State s;
        memcpy(s.origin,   client + CD_ORIGIN,   sizeof(s.origin));
        memcpy(s.velocity, client + CD_VELOCITY, sizeof(s.velocity));
        s.stamina   = at<float>(client, CD_FUSER2);
        s.on_ground = (at<int>(client, CD_FLAGS) & FL_ONGROUND) != 0;
        s.free_fall = !s.on_ground && at<int>(client, CD_WATER) < 2 &&
                      at<int>(state, ENT_MOVETYPE) == MOVETYPE_WALK;

        g_gravity = features::netround::refine(
            engine_int(sdk::offsets::hw::RVA_CL_SEQ_BASE), s, at<float>(state, ENT_GRAVITY), vars[0]);
        g_have_gravity = true;

        memcpy(client + CD_ORIGIN,   s.origin,   sizeof(s.origin));
        memcpy(client + CD_VELOCITY, s.velocity, sizeof(s.velocity));
        memcpy(client + CD_FUSER2,   &s.stamina, sizeof(s.stamina));
    }
    o_Txfer(state, client);
}

void __cdecl hk_Process(uint8_t* dst, const uint8_t* src)
{
    o_Process(dst, src);
    if (g_have_gravity && at<int>(src, ENT_NUMBER) == engine_int(sdk::offsets::hw::RVA_CL_PLAYERNUM) + 1)
        memcpy(dst + ENT_GRAVITY, &g_gravity, sizeof(g_gravity));
}

void __cdecl hk_PostRun(uint8_t* from, uint8_t* to, uint8_t* cmd, int run, double time, uint32_t seq)
{
    o_PostRun(from, to, cmd, run, time, seq);
    const int n = static_cast<int>(seq);
    if (cheats::g.legitbot)
        features::bullet::note(from, to, cmd, time, n, n == engine_int(sdk::offsets::hw::RVA_CL_SEQ_BASE) + 1);
}

bool write_slot(void** slot, void* value)
{
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    *slot = value;
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

bool install_slots()
{
    void** txfer   = reinterpret_cast<void**>(g_hw + sdk::offsets::hw::RVA_CB_HUD_TXFERLOCALOVERRIDES);
    void** process = reinterpret_cast<void**>(g_hw + sdk::offsets::hw::RVA_CB_HUD_PROCESSPLAYERSTATE);
    if (*txfer == reinterpret_cast<void*>(hk_Txfer)) return true;
    if (!*txfer || !*process) { core::log::err("prediction: cldll yuvalari bos"); return false; }

    o_Txfer   = reinterpret_cast<Fn_Txfer>(*txfer);
    o_Process = reinterpret_cast<Fn_Process>(*process);
    if (!write_slot(process, reinterpret_cast<void*>(hk_Process))) {
        core::log::err("prediction: cldll yuvalari yazilamadi");
        return false;
    }
    if (!write_slot(txfer, reinterpret_cast<void*>(hk_Txfer))) {
        write_slot(process, reinterpret_cast<void*>(o_Process));
        core::log::err("prediction: cldll yuvalari yazilamadi");
        return false;
    }
    g_txfer_slot = txfer; g_process_slot = process;
    core::log::info("prediction: sunucu durumu hooked (slot=%p)", txfer);
    return true;
}

bool install_post_slot()
{
    void** slot = reinterpret_cast<void**>(g_hw + sdk::offsets::hw::RVA_CB_HUD_POSTRUNCMD);
    if (*slot == reinterpret_cast<void*>(hk_PostRun)) return true;
    o_PostRun = reinterpret_cast<Fn_PostRun>(*slot);
    if (!o_PostRun || !write_slot(slot, reinterpret_cast<void*>(hk_PostRun))) {
        core::log::err("prediction: HUD_PostRunCmd yuvasi yazilamadi, mermi hesabi kapali");
        return false;
    }
    g_post_slot = slot;
    return true;
}

bool find_jump_cut()
{
    uintptr_t cl = 0; size_t size = 0;
    if (!core::mem::module_range("client.dll", cl, size) || size < RVA_ZERO + sizeof(float)) {
        core::log::err("prediction: client.dll yok ya da beklenen surum degil");
        return false;
    }
    // fst [esp+4] / fcomp 0 / fnstsw ax / test ah,41 / jnp +3C / add ecx,5C / push ecx / call
    uint8_t expect[] = { 0xD9,0x54,0x24,0x04, 0xD8,0x1D,0,0,0,0, 0xDF,0xE0, 0xF6,0xC4,0x41,
                         JNP,0x3C, 0x83,0xC1,0x5C, 0x51, 0xE8 };
    const uintptr_t zero = cl + RVA_ZERO;
    memcpy(expect + 6, &zero, 4);

    uint8_t* code = reinterpret_cast<uint8_t*>(cl + RVA_JUMP_CUT);
    if (memcmp(code, expect, sizeof(expect)) != 0) {
        core::log::err("prediction: PM_Jump beklenen gibi degil, hiz kesmeye dokunulmadi");
        return false;
    }
    g_cut = code + CUT_BRANCH;
    return true;
}

} // namespace

bool install()
{
    g_hw = reinterpret_cast<uintptr_t>(GetModuleHandleA("hw.dll"));
    if (!g_hw) { core::log::err("prediction: hw.dll yok"); return false; }
    const bool slots = install_slots();
    const bool cut   = g_cut || find_jump_cut();
    const bool post  = install_post_slot();
    return slots && cut && post;
}

void remove()
{
    reset();
    g_cut = nullptr;
    if (g_txfer_slot)   write_slot(g_txfer_slot,   reinterpret_cast<void*>(o_Txfer));
    if (g_process_slot) write_slot(g_process_slot, reinterpret_cast<void*>(o_Process));
    if (g_post_slot)    write_slot(g_post_slot,    reinterpret_cast<void*>(o_PostRun));
    g_txfer_slot = g_process_slot = g_post_slot = nullptr;
}

void note()
{
    if (!g_txfer_slot) return;
    using namespace sdk::offsets::hw;
    const int mask = engine_int(RVA_CL_SEQ_MASK);
    const int next = engine_int(RVA_CL_SEQ_OUTGOING);
    const int last = next - 1;
    const int msec = *reinterpret_cast<const uint8_t*>(g_hw + RVA_CL_COMMANDS + 76u * (last & mask) + 2);

    // Bekleyen komut bu sınırı bulunca motor tahmin yapmaz, pmove eski kalır.
    const uint8_t* pm = next + 1 - engine_int(RVA_CL_SEQ_BASE) < mask ? pmove() : nullptr;
    if (!pm) { features::netround::remember(last, msec, nullptr); return; }

    features::netround::State s;
    memcpy(s.origin,   pm + PM_ORIGIN,   sizeof(s.origin));
    memcpy(s.velocity, pm + PM_VELOCITY, sizeof(s.velocity));
    s.stamina   = at<float>(pm, PM_FUSER2);
    s.on_ground = at<int>(pm, PM_ONGROUND) != -1;
    s.free_fall = !s.on_ground && at<int>(pm, PM_WATER) < 2 && at<int>(pm, PM_MOVETYPE) == MOVETYPE_WALK;
    features::netround::remember(last, msec, &s);
}

bool sure_landing()
{
    return g_txfer_slot &&
           features::netround::sure_landing(engine_int(sdk::offsets::hw::RVA_CL_SEQ_OUTGOING) - 1);
}

void keep_speed(bool on)
{
    if (!g_cut || on == g_keep) return;
    DWORD old;
    if (!VirtualProtect(g_cut, 1, PAGE_EXECUTE_READWRITE, &old)) return;
    *g_cut = on ? JMP : JNP;
    VirtualProtect(g_cut, 1, old, &old);
    FlushInstructionCache(GetCurrentProcess(), g_cut, 1);
    g_keep = on;
}

void reset()
{
    keep_speed(false);
    g_have_gravity = false;
    features::netround::reset();
}

} // namespace hooks::prediction
