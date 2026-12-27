#include "playerinfo.h"
#include "offsets.h"

#include <windows.h>
#include <cstring>

namespace sdk { namespace pinfo {

static Info   g_info[33];
static double g_next[33];
static double g_now    = 0.0;
static int    g_budget = 0;

static const Info k_empty = { { 0 }, 0, false, 0 };

using PfnGetPlayerInfo = void(__cdecl*)(int idx, void* pi);

// Model adından takım: 1 = T, 2 = CT, 0 = bilinmiyor. Yalnız sunucu takım
// bildirmemişse kullanılır. Özel modeller takımı adın bir parçasında taşır:
// dm_ct_model, d_admins_te, vip_bt_terro, te_17389, ctt11_xmas, gsg12...
static int team_from_model(const char* m)
{
    if (!m) return 0;
    if (_stricmp(m, "vip") == 0) return 2;       // oyunun kendi VIP modeli
    static const struct { const char* key; int team; bool prefix; } KEYS[] = {
        { "terro", 1, true  }, { "leet", 1, true }, { "arctic", 1, true },
        { "guerilla", 1, true }, { "t", 1, false }, { "te", 1, false },
        { "tt", 1, false }, { "tea", 1, false },
        { "urban", 2, true }, { "gsg", 2, true }, { "sas", 2, false },
        { "gign", 2, true }, { "counter", 2, true }, { "ct", 2, false },
        { "cts", 2, false }, { "cta", 2, false }, { "ctt", 2, false },
        { "cot", 2, false },
    };
    while (*m) {
        char part[32];
        int  n = 0;
        for (; *m && *m != '_' && *m != '-' && *m != ' '; ++m)
            if (n < 31) part[n++] = (*m >= 'A' && *m <= 'Z') ? char(*m + 32) : *m;
        while (n > 0 && part[n - 1] >= '0' && part[n - 1] <= '9') --n;   // ct2 -> ct
        part[n] = '\0';
        if (*m) ++m;
        for (const auto& k : KEYS) {
            if (k.prefix ? strncmp(part, k.key, strlen(k.key)) == 0
                         : strcmp(part, k.key) == 0) return k.team;
        }
    }
    return 0;
}

// client.dll'deki TeamInfo takim dizisi (her zaman yuklu, bir kez cozulur).
static int team_from_client(int idx)
{
    static uintptr_t s_cl = 0;
    if (!s_cl) s_cl = reinterpret_cast<uintptr_t>(GetModuleHandleA("client.dll"));
    if (!s_cl) return 0;
    int t = 0;
    __try {
        const short v = *reinterpret_cast<const short*>(
            s_cl + offsets::client::RVA_PLAYER_TEAM_ARRAY +
            (size_t)idx * offsets::client::PLAYER_TEAM_STRIDE);
        if (v == 1 || v == 2) t = v;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        t = 0;
    }
    return t;
}

// __try/__except kullandığı için burada yıkıcısı olan nesne olamaz.
static void refresh(uintptr_t hw, int idx)
{
    auto pfn = reinterpret_cast<PfnGetPlayerInfo>(
                   hw + offsets::hw::RVA_FN_GetPlayerInfo);

    alignas(4) unsigned char buf[64] = { 0 };
    char name[sizeof(Info::name)] = { 0 };
    int  team = 0;
    __try {
        pfn(idx, buf);
        const char* nm = *reinterpret_cast<const char* const*>(buf + 0);
        const char* md = *reinterpret_cast<const char* const*>(buf + 12);
        if (nm && nm[0]) {
            strncpy(name, nm, sizeof(name) - 1);
            // Takim once motorun TeamInfo dizisinden; orada yoksa model adindan.
            team = team_from_client(idx);
            if (team == 0) team = team_from_model(md);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        name[0] = '\0';
        team    = 0;
    }

    Info& o = g_info[idx];
    const bool valid = name[0] != '\0';
    // Renkli sohbet eklentileri oyuncuyu bir an "SPECTATOR" gösterir; aynı
    // oyuncunun bilinen takımı bu yüzden silinmez.
    if (valid && team == 0 && o.valid && strcmp(o.name, name) == 0) team = o.team;
    if (o.valid == valid && o.team == team && strcmp(o.name, name) == 0) return;

    memcpy(o.name, name, sizeof(o.name));
    o.team  = team;
    o.valid = valid;
    ++o.gen;          // ESP etiketini buna bakarak yeniden kurar
}

const Info& get(uintptr_t hw, int idx)
{
    if (!hw || idx < 1 || idx > 32) return k_empty;

    if (g_now >= g_next[idx] && g_budget > 0) {
        --g_budget;
        // Slot başına ~4 Hz; indeks kaydırması aynı frame'de yığılmayı önler.
        g_next[idx] = g_now + 0.25 + idx * 0.003;
        refresh(hw, idx);
    }
    return g_info[idx];
}

void begin_frame(double now_sec)
{
    g_now    = now_sec;
    g_budget = 8;          // frame başına en fazla 8 motor çağrısı
}

void reset()
{
    memset(g_info, 0, sizeof(g_info));
    memset(g_next, 0, sizeof(g_next));
}

}} // namespace sdk::pinfo
