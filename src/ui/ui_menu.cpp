// =========================================================================
//  Menü düzeni:  simge çubuğu  |  başlık (sekmeler + arama)  +  kartlar
//
//  Düzen kuralları:
//    * Kartlar iki sütuna yerleşir, yükseklikleri içeriğe göre otomatik.
//    * Her ayar bir satır: etiket solda, kontrol sağda.
//    * Açılış/kapanış ve sayfa geçişi animate_draw_data() içinde, bitmiş
//      köşe verisi üzerinde yapılır; sayfa kodu animasyondan habersizdir.
// =========================================================================
#include "ui.h"

#include "../features/cheats.h"
#include "../sdk/offsets.h"
#include "../sdk/bonecache.h"
#include "../features/footsteps.h"
#include "../features/nadepredict.h"
#include "../features/legitbot.h"

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdarg>

// --- başka çeviri birimlerindeki teşhis sayaçları --------------------------
namespace hooks { namespace chams {
    extern int g_dbg_calls; extern int g_dbg_hits;
}}
namespace hooks { namespace createmove {
    extern int   g_dbg_aim_last_idx;
    extern int   g_dbg_aim_targets;
    extern int   g_dbg_aim_hitbox;
    extern bool  g_dbg_aim_bone;
    extern float g_dbg_aim_last_pitch;
    extern float g_dbg_aim_last_yaw;
    extern unsigned int g_dbg_seed;
    extern int   g_dbg_seed_byte;
    extern float g_dbg_seed_x;
    extern float g_dbg_seed_y;
    extern int   g_dbg_seed_passed;
    extern int   g_dbg_seed_blocked;
    extern int   g_dbg_seed_forced;
    extern int   g_dbg_seed_hold;
    extern bool  g_dbg_seed_ok;
}}
namespace hooks { namespace removals {
    extern int g_dbg_calls; extern int g_dbg_removed;
}}
namespace hooks { namespace wgl {
    extern int g_dbg_scanned, g_dbg_has_model, g_dbg_has_health, g_dbg_w2s_ok;
    extern int g_dbg_last_mdl, g_dbg_last_hp, g_dbg_last_team;
}}

namespace ui {

// -------------------------------------------------------------------------
//  Marka — değiştirmek istersen tek satır.
// -------------------------------------------------------------------------
static const char* BRAND = "CS16";

// Eski Aimbot/Ragebot sayfası. LegitBot kullanıldığı için gizli; geri açmak
// için true yap. Triggerbot yalnızca o kod yolunda çalıştığından onunla gizli.
static constexpr bool SHOW_AIMBOT = false;

static constexpr float WIN_W  = 780.f;
static constexpr float WIN_H  = 540.f;
static constexpr float SIDE_W = 76.f;
static constexpr float HEAD_H = 60.f;
static constexpr float FOOT_H = 30.f;
static constexpr float PAD    = 12.f;
static constexpr float GAP    = 16.f;
static constexpr float TG     = 30.f;    // anahtar genişliği
static float           SL     = 150.f;   // kaydırıcı genişliği (dar pencerede küçülür)

enum Page { PG_HOME = 0, PG_AIM, PG_LEGIT, PG_VIS, PG_MOVE, PG_MISC, PG_SET, PG_COUNT };

static constexpr int MAX_TABS = 4;
struct NavDef { Icon ic; const char* title; const char* tabs[MAX_TABS]; };
static const NavDef NAV[PG_COUNT] = {
    { IC_HOME, "DASHBOARD", { "Genel" } },
    { IC_CAM,  "AIMBOT",    { "Genel" } },
    { IC_AIM,  "LEGITBOT",  { "Hedefleme", "Ateş", "Durum" } },
    { IC_EYE,  "VISUALS",   { "ESP", "Chams", "Dünya", "Kaldırma" } },
    { IC_MOVE, "MOVEMENT",  { "Genel" } },
    { IC_MISC, "MISC",      { "No-Spread" } },
    { IC_GEAR, "SETTINGS",  { "Genel", "Debug" } },
};

static int   g_page = PG_HOME;
static int   g_tab[PG_COUNT] = {};
static float g_vis      = 0.f;    // 0 = kapalı, 1 = tam açık
static float g_page_vis = 1.f;    // sayfa geçişi
static bool  g_scroll_top = false;
static ImVec2      g_center(0.f, 0.f);
static ImDrawList* g_backdrop = nullptr;

static bool page_visible(int pg) { return pg != PG_AIM || SHOW_AIMBOT; }

static void go(int page, int tab) {
    if (page == g_page && tab == g_tab[page]) return;
    g_page = page;
    g_tab[page] = tab;
    g_page_vis = 0.f;
    g_scroll_top = true;
}

// -------------------------------------------------------------------------
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
static inline float ease_out(float t) { t = 1.f - t; return 1.f - t * t * t; }

static ImU32 mix(ImU32 a, ImU32 b, float t) {
    ImVec4 A = v4(a), B = v4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(
        lerpf(A.x,B.x,t), lerpf(A.y,B.y,t), lerpf(A.z,B.z,t), lerpf(A.w,B.w,t)));
}
static ImU32 fade(ImU32 c, float a) {
    ImVec4 f = v4(c); f.w *= a;
    return ImGui::ColorConvertFloat4ToU32(f);
}

static bool in_game() {
    uintptr_t hw = (uintptr_t)GetModuleHandleA("hw.dll");
    return hw && *reinterpret_cast<int*>(hw + sdk::offsets::hw::RVA_CLS_STATE) == 5;
}

static void NextColumn() {
    ImGui::EndGroup();
    ImGui::SameLine(0.f, GAP);
    ImGui::BeginGroup();
}

static void TextDim(const char* fmt, ...) {
    char b[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    ImGui::PushFont(font_small);
    ImGui::PushStyleColor(ImGuiCol_Text, v4(col::text_dim));
    ImGui::TextUnformatted(b);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.f, 6.f));
}

// =========================================================================
//  Hareketli arka plan — karartma + birbirine bağlanan noktalar
// =========================================================================
static void draw_backdrop(float a)
{
    g_backdrop = ImGui::GetBackgroundDrawList();
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    if (d.x < 1.f || d.y < 1.f) return;

    struct Dot { float x, y, vx, vy; };       // 0..1 konum, piksel/sn hız
    static constexpr int   MAX_DOTS = 90;
    static constexpr float LINK     = 135.f;  // bu mesafeden yakın noktalar bağlanır
    static Dot  dots[MAX_DOTS];
    static bool ready = false;
    if (!ready) {
        unsigned s = 0x2545F491u;
        auto rnd = [&s] { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s & 0xFFFF) / 65535.f; };
        for (Dot& p : dots) {
            float ang = rnd() * 6.2831853f, spd = 10.f + rnd() * 20.f;
            p = { rnd(), rnd(), cosf(ang) * spd, sinf(ang) * spd };
        }
        ready = true;
    }

    int n = (int)(d.x * d.y / 13000.f);
    n = n < 35 ? 35 : (n > MAX_DOTS ? MAX_DOTS : n);
    float dt = ImGui::GetIO().DeltaTime;
    if (dt > 0.05f) dt = 0.05f;

    g_backdrop->AddRectFilled(ImVec2(0.f, 0.f), d, fade(IM_COL32(0x05,0x07,0x0C,0xFF), 0.62f * a));

    ImVec2 pt[MAX_DOTS];
    for (int i = 0; i < n; ++i) {
        Dot& p = dots[i];
        p.x += p.vx * dt / d.x;
        p.y += p.vy * dt / d.y;
        if (p.x < 0.f) { p.x = 0.f; p.vx = -p.vx; } else if (p.x > 1.f) { p.x = 1.f; p.vx = -p.vx; }
        if (p.y < 0.f) { p.y = 0.f; p.vy = -p.vy; } else if (p.y > 1.f) { p.y = 1.f; p.vy = -p.vy; }
        pt[i] = ImVec2(p.x * d.x, p.y * d.y);
    }
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
            float dx = pt[i].x - pt[j].x, dy = pt[i].y - pt[j].y;
            float q = dx * dx + dy * dy;
            if (q >= LINK * LINK) continue;
            float k = 1.f - sqrtf(q) / LINK;
            g_backdrop->AddLine(pt[i], pt[j], fade(col::accent, clamp01(k * 1.3f) * 0.60f * a), 1.f);
        }
    for (int i = 0; i < n; ++i)
        g_backdrop->AddCircleFilled(pt[i], 1.7f, fade(IM_COL32(0xA8,0xD2,0xFF,0xFF), 0.90f * a), 8);
}

// =========================================================================
//  Açılış / kapanış / sayfa geçişi
// =========================================================================
void animate_draw_data(ImDrawData* dd)
{
    if (!dd || g_vis <= 0.f || (g_vis >= 1.f && g_page_vis >= 1.f)) return;

    const float e  = ease_out(g_vis);
    const float pe = ease_out(g_page_vis);
    const float sc = 0.90f + 0.10f * e;
    const float oy = (1.f - e) * 16.f;
    auto tx = [&](float x) { return g_center.x + (x - g_center.x) * sc; };
    auto ty = [&](float y) { return g_center.y + (y - g_center.y) * sc + oy; };

    for (ImDrawList* dl : dd->CmdLists) {
        if (dl == g_backdrop) continue;       // arka plan ve ESP yerinde kalır
        const bool body = dl->_OwnerName && strstr(dl->_OwnerName, "##body") != nullptr;
        const float a = e * (body ? pe : 1.f);
        for (ImDrawVert& v : dl->VtxBuffer) {
            v.pos.x = tx(v.pos.x);
            v.pos.y = ty(v.pos.y);
            ImU32 va = (v.col >> IM_COL32_A_SHIFT) & 0xFF;
            v.col = (v.col & ~IM_COL32_A_MASK) | ((ImU32)(va * a + 0.5f) << IM_COL32_A_SHIFT);
        }
        for (ImDrawCmd& c : dl->CmdBuffer)
            c.ClipRect = ImVec4(tx(c.ClipRect.x), ty(c.ClipRect.y), tx(c.ClipRect.z), ty(c.ClipRect.w));
    }
}

// =========================================================================
//  Renk seçici — küçük kare (T / CT)
// =========================================================================
static void ColorRow(const char* label, float* rgba, const char* id)
{
    Row(label, 26.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.f, 3.f));
    ImGui::ColorEdit4(id, rgba,
        ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
        ImGuiColorEditFlags_AlphaPreview | ImGuiColorEditFlags_NoBorder);
    ImGui::PopStyleVar(2);
}

// =========================================================================
//  AIMBOT / RAGEBOT — SHOW_AIMBOT kapalıyken menüde görünmez
// =========================================================================
static void page_aimbot(float cw)
{
    using cheats::g;
    const char* hitboxes[] = { "Head", "Chest", "Pelvis", "Feet" };
    const char* prios[]    = { "Crosshair", "Mesafe" };

    ImGui::BeginGroup();
    {
        BeginCard("Aimbot", cw);
        Row("Etkin", 44.f);                        Toggle("##aim_on", &g.aimbot);
        Row("Silent aim", 44.f,
            "Sadece gönderilen komutun açısı değişir, ekrandaki görüş sabit kalır.");
                                                   Toggle("##aim_sil", &g.aimbot_silent);
        Row("Duvar kontrolü", 44.f,
            "Arada katı duvar varsa hedefe kilitlenme.");
                                                   Toggle("##aim_wc", &g.aim_wallcheck);
        EndCard();

        BeginCard("Hedefleme", cw);
        Row("FOV", 160.f, "Crosshair çevresindeki arama konisi (derece).");
                                                   SliderF("##aim_fov", &g.aimbot_fov, 1.f, 180.f, 160.f, "%.0f°");
        Row("Yumuşatma", 160.f, "0 = anında kilitlen, 20 = yavaş takip.");
                                                   SliderF("##aim_sm", &g.aimbot_smooth, 0.f, 20.f, 160.f, "%.1f");
        Row("Hitbox", 120.f);                      Dropdown("##aim_hb", &g.aimbot_hitbox, hitboxes, 4, 120.f);
        EndCard();

        BeginCard("Ragebot", cw);
        Row("Etkin", 44.f,
            "Agresif profil: 360° arama, yumuşatma yok, hitbox taraması, "
            "sticky hedef yok. Açıkken yukarıdaki aimbot ayarlarını EZER "
            "(aimbot toggle'ı kapalı olsa da çalışır).");
                                                   Toggle("##rage_on", &g.rage);
        Row("Silent", 44.f,
            "Sadece gönderilen komutun açısı değişir, ekrandaki görüş sabit.");
                                                   Toggle("##rage_sil", &g.rage_silent);
        Row("Duvar kontrolü", 44.f,
            "Kapalı aim noktasını atla. Tarama ile birlikte: kafa kapalıysa "
            "göğüs/pelvis denenir.");
                                                   Toggle("##rage_wc", &g.rage_wallcheck);
        Row("Hitbox taraması", 44.f,
            "Head→Chest→Pelvis→Feet sırayla denenir, görünür ilk nokta "
            "hedef alınır. Kapalıysa tek sabit hitbox kullanılır.");
                                                   Toggle("##rage_scan", &g.rage_hitbox_scan);
        if (!g.rage_hitbox_scan) {
            Row("Sabit hitbox", 120.f);            Dropdown("##rage_hb", &g.rage_hitbox, hitboxes, 4, 120.f);
        }
        Row("FOV", 160.f, "180° = tam arama; koni kontrolü tamamen kapanır.");
                                                   SliderF("##rage_fov", &g.rage_fov, 1.f, 180.f, 160.f, "%.0f°");
        Row("Öncelik", 120.f,
            "Crosshair = en küçük açı farkı. Mesafe = en yakın düşman.");
                                                   Dropdown("##rage_pri", &g.rage_priority, prios, 2, 120.f);
        Row("Gerçek hitbox", 44.f,
            "Aim noktası = modelin studio hitbox'ı × canlı bone matrisi "
            "(head = bone 7 'Bip01 Head', 9 oyuncu modelinde doğrulandı). "
            "Eğilen/zıplayan/yatan oyuncuda da kafa gerçekten nerede ise "
            "orayı hedefler. Düşman o kare çizilmediyse origin+Z tahminine "
            "düşer.");
                                                   Toggle("##rage_bone", &g.rage_bone_aim);
        Row("Otomatik ateş", 44.f);                Toggle("##rage_af", &g.rage_auto_fire);
        Row("Auto-stop", 44.f,
            "Ateş edilen tick'te hareket girdisi kesilir. CS 1.6'da isabet "
            "katsayısı hıza bağlı olduğu için saçılma daralır — ama düşman "
            "göründüğü sürece yerinde çivilenirsin.");
                                                   Toggle("##rage_as", &g.rage_auto_stop);
        EndCard();
    }
    ImGui::EndGroup();

    ImGui::SameLine(0.f, 14.f);
    ImGui::BeginGroup();
    {
        BeginCard("Ateş", cw);
        Row("Otomatik ateş", 44.f, "Hedef bulunduğunda tetiğe basar.");
                                                   Toggle("##aim_af", &g.aim_auto_fire);
        Row("Triggerbot", 44.f, "Crosshair hedefin üstündeyken ateş eder.");
                                                   Toggle("##aim_tb", &g.triggerbot);
        Row("Geri tepme yok", 44.f);               Toggle("##aim_nr", &g.no_recoil);
        EndCard();

        BeginCard("İnsanlaştırma", cw);
        Row("Maks. dönüş", 160.f,
            "Sunucuya giden açının tick başına en fazla dönüşü (derece). "
            "8 = çok hızlı, 4 = insan. Snap yok: hedefe yumuşak yaklaşır, "
            "hedefte kalır ve hedef kaybolunca yumuşakça geri döner.");
                                     SliderF("##aim_step", &g.aim_max_step, 1.f, 15.f, 160.f, "%.1f°");
        Row("Ateş toleransı", 160.f,
            "Açı hedefe bu kadar yaklaşınca ateş edilir. Küçük = daha isabetli "
            "ama daha çok bekler; büyük = daha hızlı ama sapabilir.");
                                     SliderF("##aim_tol", &g.aim_fire_tol, 0.05f, 2.f, 160.f, "%.2f°");
        Row("Titreme", 160.f,
            "Her tick açıya eklenen küçük insan titremesi. 0 = tam kilit.");
                                     SliderF("##aim_jit", &g.aim_jitter, 0.f, 0.5f, 160.f, "%.2f°");
        Row("Komut sınırı", 160.f,
            "Bir komutta sunucuya giden TOPLAM açı değişiminin sert tavanı. "
            "ReAimDetector eşiği 8°; adım + jitter + recoil telafisi üst üste "
            "binince 8° aşılabilir. 7 güvenli, 8 riskli.");
                                     SliderF("##aim_cap", &g.aim_hard_cap, 3.f, 8.f, 160.f, "%.1f°");
        Row("Recoil telafisi", 160.f,
            "Mermiyi hedefe oturtmak için punchangle'ın ne kadarını çıkarırız. "
            "%100 tam isabet ama tam telafi 'no-recoil' gibi görünür. "
            "%98 insan görünümü verir, isabeti neredeyse hiç bozmaz.");
        {
            float pc_pct = g.aim_punch_comp * 100.f;
            if (SliderF("##aim_pc", &pc_pct, 50.f, 100.f, 160.f, "%.0f%%"))
                g.aim_punch_comp = pc_pct * 0.01f;
        }
        Row("Mikro duraklama", 160.f,
            "Takip sırasında bir tick hiç ilerlememe ihtimali. İnsan gözü her "
            "tick pürüzsüz takip etmez; sakkad/düzeltme hareketleri olur.");
                                     SliderF("##aim_mp", &g.aim_micro_pause, 0.f, 10.f, 160.f, "%.1f%%");
        EndCard();

        BeginCard("Göstergeler", cw);
        Row("FOV dairesi", 44.f);                  Toggle("##aim_fc", &g.aim_fov_circle);
        EndCard();

        BeginCard("Durum", cw);
        int tgt = hooks::createmove::g_dbg_aim_last_idx;
        int thb = hooks::createmove::g_dbg_aim_hitbox;
        ImGui::PushFont(font_small);
        if (g.rage)        Badge("RAGE", col::danger);
        else if (g.aimbot) Badge("LEGIT", col::accent);
        if (g.rage || g.aimbot) {
            ImGui::SameLine(0.f, 8.f);
            if (tgt > 0) Badge("HEDEF KİLİTLİ", col::ok);
            else         Badge("HEDEF YOK", col::text_dim);
            if (tgt > 0 && thb >= 0 && thb <= 3) {
                ImGui::SameLine(0.f, 8.f);
                Badge(hitboxes[thb], col::warn);
                ImGui::SameLine(0.f, 8.f);
                Badge(hooks::createmove::g_dbg_aim_bone ? "KEMİK" : "TAHMİN",
                      hooks::createmove::g_dbg_aim_bone ? col::ok : col::text_dim);
            }
        } else {
            Badge("KAPALI", col::text_dim);
        }
        ImGui::PopFont();
        ImGui::PushFont(font_small);
        ImGui::TextColored(v4(col::text_dim),
            "hitbox yakalama  %d  (red %d)", sdk::bones::g_captures, sdk::bones::g_rejects);
        ImGui::TextColored(v4(col::text_dim),
            "kemik / tahmin   %d / %d", sdk::bones::g_bone_hits, sdk::bones::g_bone_miss);
        ImGui::PopFont();
        Hint("Aimbot açıkken geri tepme telafisi otomatik yapılır; bu yüzden "
             "\"geri tepme yok\" ayrı tutulur.");
        EndCard();
    }
    ImGui::EndGroup();
}

// =========================================================================
//  DASHBOARD
// =========================================================================
struct Feature {
    const char* label;
    bool*       on;
    const bool* needs;    // çalışması için ayrıca açık olması gereken ayar
};

static void chip_group(const char* title, const Feature* f, int n, bool ingame)
{
    ImGui::PushStyleColor(ImGuiCol_Text, v4(col::text_dim));
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0.f, 5.f));

    const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    float x = ImGui::GetCursorPosX();
    for (int i = 0; i < n; ++i) {
        float w = ChipWidth(f[i].label);
        if (i > 0 && x + w <= right) ImGui::SameLine(0.f, 6.f);
        else {
            if (i > 0) ImGui::Dummy(ImVec2(0.f, 6.f));
            x = ImGui::GetCursorPosX();
        }
        const bool live = ingame && (!f[i].needs || *f[i].needs);
        ImU32 dot = !*f[i].on ? col::text_faint : (live ? col::ok : col::accent);
        if (Chip(f[i].label, dot, *f[i].on)) *f[i].on = !*f[i].on;
        x += w + 6.f;
    }
    ImGui::Dummy(ImVec2(0.f, 9.f));
}

static void legend(ImU32 c, const char* t) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float  h = ImGui::GetTextLineHeight();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + 5.f, p.y + h * 0.5f), 3.2f, c, 12);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 13.f);
    ImGui::TextUnformatted(t);
}

static void page_home(float cw)
{
    using cheats::g;
    const bool ig = in_game();

    const Feature combat[] = {
        { "LegitBot",       &g.legitbot,       nullptr },
        { "PSilent",        &g.lgt_psilent,    &g.legitbot },
        { "Autoshoot",      &g.lgt_autoshoot,  &g.legitbot },
        { "Tapping",        &g.lgt_tapping,    &g.legitbot },
        { "Autoscope",      &g.lgt_autoscope,  &g.legitbot },
        { "Multipoint",     &g.lgt_multipoint, &g.legitbot },
        { "Prediction",     &g.lgt_pred,       &g.legitbot },
        { "Recoil",         &g.lgt_recoil,     &g.legitbot },
        { "No-Spread",      &g.nospread_seed,  nullptr },
    };
    const Feature visual[] = {
        { "ESP",            &g.esp,            nullptr },
        { "Glow",           &g.esp_vis_glow,   &g.esp },
        { "Chams",          &g.esp_chams,      nullptr },
        { "Ayak sesi",      &g.footsteps,      nullptr },
        { "Bomba yörüngesi",&g.nade_predict,   nullptr },
        { "Atış önizleme",  &g.nade_preview,   nullptr },
        { "Duman yok",      &g.no_smoke,       nullptr },
        { "Flash yok",      &g.no_flash_model, nullptr },
    };
    const Feature move[] = {
        { "Bunnyhop",       &g.bhop,           nullptr },
        { "3. şahıs",       &g.thirdperson,    nullptr },
    };
    int active = 0;
    auto tally = [&](const Feature* f, int n) {
        for (int i = 0; i < n; ++i) active += *f[i].on && (!f[i].needs || *f[i].needs);
    };
    tally(combat, IM_ARRAYSIZE(combat));
    tally(visual, IM_ARRAYSIZE(visual));
    tally(move,   IM_ARRAYSIZE(move));

    ImGui::BeginGroup();
    {
        BeginCard("##ozet", cw);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        float  w = ImGui::GetContentRegionAvail().x;

        ImGui::PushFont(font_title);
        BoldText(dl, ImVec2(p.x, p.y + 3.f), col::text, BRAND);
        float bw = ImGui::CalcTextSize(BRAND).x;
        ImGui::PopFont();
        dl->AddText(ImVec2(p.x + bw + 7.f, p.y + 6.f), col::accent, "internal");

        ImGui::PushFont(font_small);
        static const char* build = "Derleme " __DATE__;
        dl->AddText(ImVec2(p.x + w - ImGui::CalcTextSize(build).x, p.y + 8.f), col::text_faint, build);
        dl->AddRectFilledMultiColor(ImVec2(p.x, p.y + 34.f), ImVec2(p.x + w, p.y + 35.f),
                                    col::track, fade(col::track, 0.f), fade(col::track, 0.f), col::track);
        dl->AddText(ImVec2(p.x, p.y + 46.f), col::text_faint, "AKTİF");
        dl->AddText(ImVec2(p.x + 108.f, p.y + 46.f), col::text_faint, "KISAYOLLAR");
        ImGui::PopFont();

        char num[16];
        snprintf(num, sizeof(num), "%d", active);
        const float ty = p.y + 68.f;
        BoldText(dl, ImVec2(p.x, ty), col::text, num);
        dl->AddText(ImVec2(p.x + ImGui::CalcTextSize(num).x + 6.f, ty), col::text_dim, "özellik açık");

        ImGui::SetCursorScreenPos(ImVec2(p.x + 108.f, ty - 3.f));
        KeyCap("INS");
        ImGui::SameLine(0.f, 0.f);
        ImVec2 q = ImGui::GetCursorScreenPos();
        dl->AddText(ImVec2(q.x + 6.f, ty), col::text_dim, "menü");
        ImGui::SetCursorScreenPos(ImVec2(q.x + 6.f + ImGui::CalcTextSize("menü").x + 12.f, ty - 3.f));
        KeyCap("Ctrl+F");
        ImGui::SameLine(0.f, 0.f);
        q = ImGui::GetCursorScreenPos();
        dl->AddText(ImVec2(q.x + 6.f, ty), col::text_dim, "arama");
        ImGui::SetCursorScreenPos(ImVec2(p.x, ty + 19.f));
        ImGui::Dummy(ImVec2(w, 0.f));
        EndCard();

        BeginCard("Hızlı Ayarlar", cw);
        Row("LegitBot", TG);             Toggle("##q_lgt",  &g.legitbot);
        Row("ESP", TG);                  Toggle("##q_esp",  &g.esp);
        Row("Chams", TG);                Toggle("##q_ch",   &g.esp_chams);
        Row("FOV dairesi", TG);          Toggle("##q_fov",  &g.lgt_fov_circle);
        Row("Bunnyhop", TG);             Toggle("##q_bh",   &g.bhop);
        Row("3. şahıs kamerası", TG);    Toggle("##q_tp",   &g.thirdperson);
        EndCard();

        BeginCard("Canlı Durum", cw);
        if (!ig) {
            ImGui::PushStyleColor(ImGuiCol_Text, v4(col::text_dim));
            ImGui::TextUnformatted("Sunucuda değilsin");
            ImGui::PopStyleColor();
        } else if (g.legitbot) {
            const int tgt = features::legitbot::g_dbg_target;
            Badge(tgt > 0 ? "HEDEF KİLİTLİ" : "HEDEF YOK", tgt > 0 ? col::ok : col::text_dim);
        } else {
            Badge("OYUNDA", col::ok);
        }
        EndCard();
    }
    NextColumn();
    {
        BeginCard("Özellikler", cw);
        ImGui::PushStyleColor(ImGuiCol_Text, v4(col::text_dim));
        legend(col::ok,         "Çalışıyor"); ImGui::SameLine(0.f, 14.f);
        legend(col::accent,     "Hazır");     ImGui::SameLine(0.f, 14.f);
        legend(col::text_faint, "Kapalı");
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0.f, 9.f));
        chip_group("Savaş",   combat, IM_ARRAYSIZE(combat), ig);
        chip_group("Görsel",  visual, IM_ARRAYSIZE(visual), ig);
        chip_group("Hareket", move,   IM_ARRAYSIZE(move),   ig);
        EndCard();
    }
    ImGui::EndGroup();
}

// =========================================================================
//  LEGITBOT
// =========================================================================
static void page_legit(float cw, int tab)
{
    using cheats::g;
    namespace lb = features::legitbot;
    const char* prios[] = { "Crosshair", "Mesafe" };

    ImGui::BeginGroup();
    if (tab == 0) {
        BeginCard("LegitBot", cw);
        Row("Etkin", TG, "Kendi hedef seçimi, yumuşatması ve ateş mantığı olan ana nişan yolu.");
                                         Toggle("##lgt_on", &g.legitbot);
        Row("Öncelik", 120.f, "Crosshair = en küçük açı farkı. Mesafe = en yakın düşman.");
                                         Dropdown("##lgt_prio", &g.lgt_priority, prios, 2, 120.f);
        Row("FOV", SL, "Arama konisi (derece).");
                                         SliderF("##lgt_fov", &g.lgt_fov, 1.f, 180.f, SL, "%.0f°");
        Row("FOV dairesi", TG, "Arama konisini ekranda çizer.");
                                         Toggle("##lgt_fc", &g.lgt_fov_circle);
        Row("Takım filtresi", TG,
            "Açıkken SADECE düşmanlar hedeflenir. Kapalıyken takım arkadaşları da hedeflenir.");
                                         Toggle("##lgt_team", &g.lgt_team_filter);
        Row("Duvar kontrolü", TG, "Arada katı duvar varsa hedefi atla (PM_TraceLine).");
                                         Toggle("##lgt_vis", &g.lgt_visible);
        Row("PSilent", TG,
            "Açıkken yalnızca gönderilen komutun açısı değişir, ekrandaki görüş sabit kalır. "
            "Kapalıyken kamera da takip eder.");
                                         Toggle("##lgt_ps", &g.lgt_psilent);
        EndCard();

        BeginCard("Hitbox", cw);
        Row("Kafa", TG);                 Toggle("##lgt_h0", &g.lgt_hit_head);
        Row("Göğüs", TG);                Toggle("##lgt_h1", &g.lgt_hit_chest);
        Row("Mide", TG);                 Toggle("##lgt_h2", &g.lgt_hit_stomach);
        Row("Bacak", TG);                Toggle("##lgt_h3", &g.lgt_hit_legs);
        EndCard();

        NextColumn();

        BeginCard("Yumuşatma", cw);
        Row("Takip", SL,
            "Kritik sönümlü yay: yumuşak hızlanır, yumuşak durur. Yüksek = yavaş takip.");
                                         SliderF("##lgt_sm", &g.lgt_smooth, 1.f, 30.f, SL, "%.1f");
        Row("Ateş sırasında", SL, "Ateş ederken ya da autoshoot sırasında kullanılan yumuşatma.");
                                         SliderF("##lgt_smf", &g.lgt_smooth_fire, 1.f, 30.f, SL, "%.1f");
        Row("Tepki süresi", SL, "Hedef değişince nişan ve ateş için beklenen süre.");
                                         SliderI("##lgt_react", &g.lgt_react, 0, 244, SL, "%d ms");
        EndCard();

        BeginCard("Nokta ve tahmin", cw);
        Row("Multipoint", TG,
            "Hitbox merkezi + 6 yön noktası denenir; görünen ilk nokta hedef alınır.");
                                         Toggle("##lgt_mp", &g.lgt_multipoint);
        Row("Nokta ölçeği", SL, "Multipoint noktalarının merkezden uzaklığı.");
                                         SliderF("##lgt_mps", &g.lgt_mp_scale, 50.f, 100.f, SL, "%.0f%%");
        Row("Prediction", TG, "Hedefin hızına göre nişan noktasını ileri taşır.");
                                         Toggle("##lgt_pred", &g.lgt_pred);
        Row("Tahmin ufku", SL, "Kaç ms ileri tahmin. Yüksek ping'de artır, düşük ping'de 0-50.");
                                         SliderI("##lgt_predms", &g.lgt_pred_ms, 0, 200, SL, "%d ms");
        EndCard();
    }
    else if (tab == 1) {
        BeginCard("Ateş", cw);
        Row("Autoshoot", TG, "Hedef kilitliyken otomatik ateş eder.");
                                         Toggle("##lgt_as", &g.lgt_autoshoot);
        Row("Gecikme", SL, "Kilitlendikten sonra ilk atış için beklenen süre.");
                                         SliderI("##lgt_sd", &g.lgt_shoot_delay, 0, 500, SL, "%d ms");
        Row("Atış aralığı", SL, "İki atış arasındaki en kısa süre (en az 20 ms).");
                                         SliderI("##lgt_si", &g.lgt_shot_interval, 20, 500, SL, "%d ms");
        Row("Tapping", TG, "Sprey yerine tek tek atış: tepme büyüdükçe tetik bırakılır.");
                                         Toggle("##lgt_tap", &g.lgt_tapping);
        Row("Autoscope", TG, "Sniper'da hedefe kilitlenince otomatik zoom yapar.");
                                         Toggle("##lgt_scope", &g.lgt_autoscope);
        EndCard();

        BeginCard("AC Bypass", cw);
        Row("Etkin", TG, "Uzak hedefe tek tick'te dönmek yerine adım sınırı uygular.");
                                         Toggle("##lgt_ac", &g.lgt_reaim_bypass);
        Row("Güç", SL, "Sınırın ölçeği. Düşük = daha yavaş yaklaşma. 0 = sınır etkinken hiç nişan yok.");
                                         SliderF("##lgt_acs", &g.lgt_ac_strength, 0.f, 200.f, SL, "%.0f%%");
        EndCard();

        NextColumn();

        BeginCard("Geri tepme", cw);
        Row("Etkin", TG);                Toggle("##lgt_rc", &g.lgt_recoil);
        Row("Başlangıç", SL, "Bu kadar art arda tepme artışından sonra düzeltme başlar.");
                                         SliderI("##lgt_rcs", &g.lgt_recoil_start, 0, 30, SL, "%d");
        Row("Yumuşatma", SL);            SliderF("##lgt_rcsm", &g.lgt_recoil_smooth, 1.f, 30.f, SL, "%.1f");
        Row("FOV", SL, "Geri tepme sırasındaki arama FOV'u. 0 = normal FOV.");
                                         SliderF("##lgt_rcfov", &g.lgt_recoil_fov, 0.f, 180.f, SL, "%.0f°");
        Row("Pitch", SL);                SliderF("##lgt_rcp", &g.lgt_recoil_pitch, 0.f, 200.f, SL, "%.0f%%");
        Row("Yaw", SL);                  SliderF("##lgt_rcy", &g.lgt_recoil_yaw, 0.f, 200.f, SL, "%.0f%%");
        EndCard();
    }
    else {
        static const char* hbn[4] = { "Kafa", "Göğüs", "Mide", "Bacak" };
        const int tgt = lb::g_dbg_target;

        BeginCard("Hedef", cw);
        if (g.legitbot) {
            Badge(tgt > 0 ? "HEDEF KİLİTLİ" : "HEDEF YOK", tgt > 0 ? col::ok : col::text_dim);
            if (lb::g_dbg_hitbox >= 0 && lb::g_dbg_hitbox < 4) {
                ImGui::SameLine(0.f, 8.f);
                Badge(hbn[lb::g_dbg_hitbox], col::warn);
            }
            ImGui::Dummy(ImVec2(0.f, 6.f));
            Badge(lb::g_dbg_ac_blocked ? "AC SINIRI" : "AC SERBEST",
                  lb::g_dbg_ac_blocked ? col::warn : col::ok);
            ImGui::SameLine(0.f, 8.f);
            Badge(lb::g_dbg_psilent ? "PSILENT" : "GÖRÜNÜR",
                  lb::g_dbg_psilent ? col::accent : col::text_dim);
        } else {
            Badge("KAPALI", col::text_dim);
        }
        EndCard();

        NextColumn();

        BeginCard("Sayaçlar", cw);
        TextDim("hedef %d    atış %d", tgt, lb::g_dbg_shots);
        TextDim("nişan açısı %.2f , %.2f", lb::g_dbg_aim_pitch, lb::g_dbg_aim_yaw);
        TextDim("taranan %d    model %d    canlı %d",
                lb::g_dbg_ent_scan, lb::g_dbg_ent_model, lb::g_dbg_ent_alive);
        TextDim("takım %d    FOV içinde %d    görünür %d",
                lb::g_dbg_ent_team, lb::g_dbg_ent_fov, lb::g_dbg_ent_vis);
        TextDim("dt %.1f ms    omega %.1f/s", lb::g_dbg_dt, lb::g_dbg_factor);
        EndCard();
    }
    ImGui::EndGroup();
}

// =========================================================================
//  VISUALS
// =========================================================================
static void page_visuals(float cw, int tab)
{
    using cheats::g;
    const char* modes[] = { "GlowShell", "TransColor", "TransAdd", "Glow" };

    ImGui::BeginGroup();
    if (tab == 0) {
        BeginCard("ESP", cw);
        Row("Etkin", TG);                Toggle("##esp_on", &g.esp);
        Row("2D glow kutu", TG, "Görünen hedef yeşil, duvar arkası kırmızı parlar.");
                                         Toggle("##esp_glow", &g.esp_vis_glow);
        EndCard();

        BeginCard("Teşhis", cw);
        TextDim("taranan %d    model %d", hooks::wgl::g_dbg_scanned, hooks::wgl::g_dbg_has_model);
        TextDim("can > 0: %d    ekrana düşen %d", hooks::wgl::g_dbg_has_health, hooks::wgl::g_dbg_w2s_ok);
        EndCard();

        NextColumn();

        BeginCard("Takım renkleri", cw);
        ColorRow("Terrorist",         g.col_t,  "##col_t");
        ColorRow("Counter-Terrorist", g.col_ct, "##col_ct");
        ImGui::Dummy(ImVec2(0.f, 8.f));
        // iki örnek kutu
        ImVec2 p = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x, h = 92.f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), col::content, 8.f);
        const float* cols[2] = { g.col_t, g.col_ct };
        const float bw = 15.f, bh = 30.f, cy = p.y + h * 0.5f;
        for (int i = 0; i < 2; ++i) {
            float cx = p.x + w * (i ? 0.68f : 0.32f);
            ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(cols[i][0], cols[i][1], cols[i][2], cols[i][3]));
            dl->AddRect(ImVec2(cx - bw, cy - bh), ImVec2(cx + bw, cy + bh), c, 6.f, 0, 1.5f);
        }
        ImGui::Dummy(ImVec2(w, h));
        EndCard();
    }
    else if (tab == 1) {
        BeginCard("Chams", cw);
        Row("Etkin", TG, "Duvar arkasında kalan oyuncu modelini duvarın içinden gösterir; açıkta kalan kısım "
            "normal çizilir. Cesetler gösterilmez.");
                                         Toggle("##ch_on", &g.esp_chams);
        Row("Efekt", 120.f, "TransAdd = parlak hayalet. GlowShell = modelin çevresinde kabuk. TransColor ve Glow = "
            "yarı saydam model, ikisi aynı görünür.");
                                         Dropdown("##ch_md", &g.esp_chams_mode, modes, 4, 120.f);
        Row("Yoğunluk", SL);             SliderI("##ch_amt", &g.esp_chams_amt, 1, 255, SL);
        EndCard();

        NextColumn();

        BeginCard("Test", cw);
        Row("Takım filtresiz", TG,
            "Yerel oyuncu hariç herkesi boyar; efektin çalıştığını doğrulamak için.");
                                         Toggle("##ch_all", &g.esp_chams_all);
        ImGui::Dummy(ImVec2(0.f, 4.f));
        TextDim("StudioDrawPlayer çağrısı %d    boyanan %d",
                hooks::chams::g_dbg_calls, hooks::chams::g_dbg_hits);
        EndCard();
    }
    else if (tab == 2) {
        BeginCard("Ayak sesi halkaları", cw);
        Row("Etkin", TG,
            "Koşan oyuncunun ayağına yerde genişleyen halka bırakır. Duvar arkasındaki "
            "oyuncular için de çalışır.");
                                         Toggle("##fs_on", &g.footsteps);
        Row("Min hız", SL, "Bu hızın üstü duyulur koşu sayılır. Yürüme ~130, koşu ~250 birim/sn.");
                                         SliderF("##fs_sp", &g.footstep_minspeed, 60.f, 260.f, SL, "%.0f");
        Row("Halka ömrü", SL);           SliderF("##fs_life", &g.footstep_life, 0.3f, 3.0f, SL, "%.1f sn");
        Row("Yarıçap", SL);              SliderF("##fs_rad", &g.footstep_radius, 16.f, 120.f, SL, "%.0f");
        Row("Takım arkadaşları", TG, "Kapalıyken sadece düşmanların adımları gösterilir.");
                                         Toggle("##fs_team", &g.footstep_team);
        EndCard();

        NextColumn();

        BeginCard("El bombası yörüngesi", cw);
        Row("Havadaki bombalar", TG, "Atılmış her bombanın nereye düşeceğini çizer. HE ve flash için patlayacağı yer.");
                                         Toggle("##nd_on", &g.nade_predict);
        Row("Atış önizleme", TG, "Şimdi atsan nereye düşeceğini gösterir. HE ve flash için patlayacağı yer (1,5 sn).");
                                         Toggle("##nd_pv", &g.nade_preview);
        Row("Sekme sayısı", SL,
            "Kaç sekme simüle edilsin. Çizginin parlak kısmı (ilk çarpma) kesin, sönük kısmı yaklaşıktır.");
                                         SliderI("##nd_b", &g.nade_bounces, 0, 10, SL);
        Row("İniş halkası", TG);         Toggle("##nd_r", &g.nade_landing_ring);
        ImGui::Dummy(ImVec2(0.f, 4.f));
        TextDim("aktif yörünge %d    halka %d",
                features::nadepredict::count(), features::footsteps::count());
        EndCard();
    }
    else {
        BeginCard("Model kaldırma", cw);
        Row("Duman", TG,
            "Duman bombasının modelini, duman sprite'larını ve bulutun kendisini gizler.");
                                         Toggle("##rm_smoke", &g.no_smoke);
        Row("Flashbang", TG, "Flash'ın beyaz ekranını ve flashbang modelini gizler.");
                                         Toggle("##rm_flash", &g.no_flash_model);
        ImGui::Dummy(ImVec2(0.f, 4.f));
        TextDim("kaldırılan %d", hooks::removals::g_dbg_removed);
        EndCard();

        NextColumn();

        BeginCard("Ekran", cw);
        Row("Geri tepme yok", TG,
            "Yalnızca ekrandaki sarsıntıyı kaldırır, LegitBot açıkken de çalışır. Merminin "
            "sekmesini sunucu hesaplar; o değişmez.");
                                         Toggle("##rm_nr", &g.no_recoil);
        Row("Ban/kick yazısını gizle", TG,
            "Yalnızca ekrandaki yazıyı gizler, ban ya da kick yine geçerlidir. Açıkken "
            "sunucudan neden atıldığını görmezsin.");
                                         Toggle("##rm_ban", &g.hide_ban_msg);
        EndCard();
    }
    ImGui::EndGroup();
}

// =========================================================================
//  MOVEMENT
// =========================================================================
static void page_movement(float cw)
{
    using cheats::g;
    ImGui::BeginGroup();
    BeginCard("Bunnyhop", cw);
    Row("Etkin", TG, "Zıplama tuşu basılıyken zıplamayı otomatik zamanlar.");
                                         Toggle("##bh_on", &g.bhop);
    Row("Otomatik strafe", TG, "Strafe'i sen atarsın; geç ya da erken bastığın tuşu her karede düzeltir, SYNC yüksek kalır. Bakışına dokunmaz.");
                                         Toggle("##bh_st", &g.bhop_strafe);
    EndCard();

    NextColumn();

    BeginCard("3. şahıs kamerası", cw);
    Row("Etkin", TG, "Kamerayı oyuncunun arkasına taşır; arada duvar varsa duvarın önünde durur.");
                                         Toggle("##tp_on", &g.thirdperson);
    Row("Mesafe", SL);                   SliderF("##tp_d", &g.thirdperson_dist, 40.f, 300.f, SL, "%.0f");
    EndCard();
    ImGui::EndGroup();
}

// =========================================================================
//  MISC
// =========================================================================
static void page_misc(float cw)
{
    using cheats::g;
    namespace cm = hooks::createmove;

    ImGui::BeginGroup();
    BeginCard("No-Spread (seed)", cw);
    Row("Etkin", TG, "Saçılması küçük seed gelene kadar ateşi tutar. Uzak sunucuda da çalışır.");
                                         Toggle("##ns_on", &g.nospread_seed);
    Row("Eşik", SL,
        "Kabul edilen en büyük saçılma çarpanı. Küçük = daha dar, ama daha çok bekleme. "
        "En dar seed bile 0.0306 sapar.");
                                         SliderF("##ns_th", &g.nospread_thresh, 0.031f, 0.50f, SL, "%.3f");
    Row("Maks. bekleme", SL,
        "Üst üste bu kadar komut tutulduysa saçılma kötü olsa da ateş eder. 0 = sınırsız.");
                                         SliderI("##ns_mh", &g.nospread_max_hold, 0, 20, SL,
                                                 g.nospread_max_hold == 0 ? "∞" : "%d");
    Row("İnsan payı", SL, "Kötü seed'lerin bu yüzdesi bilerek ateşlenir.");
                                         SliderI("##ns_skip", &g.nospread_skip, 0, 80, SL, "%d%%");
    Row("Seq offset", SL, "Gönderilecek komutun seed'i = sequence + bu. Doğrusu 1.");
                                         SliderI("##ns_so", &g.nospread_seq_off, -2, 3, SL);
    EndCard();

    NextColumn();

    BeginCard("No-Spread (kendi sunucun)", cw);
    Row("Etkin", TG, "mp.dll içindeki saçılmayı sıfırlar. Sadece kendi açtığın sunucuda çalışır.");
                                         Toggle("##nss_on", &g.no_spread);
    ImGui::Dummy(ImVec2(0.f, 4.f));
    if (GetModuleHandleA("mp.dll")) Badge("mp.dll yüklü", col::ok);
    else                            Badge("sunucu sahibi değilsin", col::warn);
    EndCard();

    BeginCard("Seed durumu", cw);
    TextDim("seed %u    bayt %d", cm::g_dbg_seed, cm::g_dbg_seed_byte);
    TextDim("sapma %+.4f , %+.4f", cm::g_dbg_seed_x, cm::g_dbg_seed_y);
    TextDim("tutulan komut %d", cm::g_dbg_seed_blocked);
    char b[96];
    snprintf(b, sizeof(b), "temiz %d   zorla %d", cm::g_dbg_seed_passed, cm::g_dbg_seed_forced);
    Badge(b, cm::g_dbg_seed_forced == 0 ? col::ok : col::warn);
    ImGui::Dummy(ImVec2(0.f, 8.f));
    if (ImGui::Button("Sayaçları sıfırla", ImVec2(ImGui::GetContentRegionAvail().x, 28.f))) {
        cm::g_dbg_seed_passed  = 0;
        cm::g_dbg_seed_blocked = 0;
        cm::g_dbg_seed_forced  = 0;
    }
    EndCard();
    ImGui::EndGroup();
}

// =========================================================================
//  SETTINGS
// =========================================================================
static void key_row(const char* label, const char* key) {
    Row(label, ImGui::CalcTextSize(key).x + 12.f);
    KeyCap(key);
}

static void page_settings(float cw, int tab)
{
    ImGui::BeginGroup();
    if (tab == 0) {
        BeginCard("Kısayollar", cw);
        key_row("Menüyü aç / kapat", "INSERT");
        key_row("Ayar ara", "Ctrl+F");
        key_row("DLL'i kaldır", "F12");
        EndCard();

        NextColumn();

        BeginCard("Hakkında", cw);
        Hint("CS 1.6 internal, eğitimsel tersine mühendislik projesi.\n"
             "Hook'lar: SDL_GL_SwapWindow (IAT), CL_CreateMove (cldll slot), StudioDrawPlayer.");
        EndCard();
        ImGui::EndGroup();
        return;
    }

    uintptr_t hw = (uintptr_t)GetModuleHandleA("hw.dll");
    BeginCard("Motor durumu", cw);
    if (hw) {
        using namespace sdk::offsets::hw;
        TextDim("cls.state %d    entities %p", *reinterpret_cast<int*>(hw + RVA_CLS_STATE),
                *reinterpret_cast<void**>(hw + RVA_CL_ENTITIES_PTR));
        TextDim("local %d    maxclients %d", *reinterpret_cast<int*>(hw + RVA_CL_PLAYERNUM),
                *reinterpret_cast<int*>(hw + RVA_CL_MAXCLIENTS));
        TextDim("seq base %d    outgoing %d", *reinterpret_cast<int*>(hw + RVA_CL_SEQ_BASE),
                *reinterpret_cast<int*>(hw + RVA_CL_SEQ_OUTGOING));
    } else {
        TextDim("hw.dll bulunamadı");
    }
    EndCard();

    BeginCard("ESP sayaçları", cw);
    TextDim("tarandı %d    model %d    can>0 %d    w2s %d",
            hooks::wgl::g_dbg_scanned, hooks::wgl::g_dbg_has_model,
            hooks::wgl::g_dbg_has_health, hooks::wgl::g_dbg_w2s_ok);
    TextDim("son: model %d    takım %d    can %d", hooks::wgl::g_dbg_last_mdl,
            hooks::wgl::g_dbg_last_team, hooks::wgl::g_dbg_last_hp);
    EndCard();

    NextColumn();

    BeginCard("Chams sayaçları", cw);
    TextDim("StudioDrawPlayer çağrı %d    boyanan %d",
            hooks::chams::g_dbg_calls, hooks::chams::g_dbg_hits);
    EndCard();

    BeginCard("Hitbox yakalama", cw);
    TextDim("yakalanan %d    red %d", sdk::bones::g_captures, sdk::bones::g_rejects);
    EndCard();

    if (SHOW_AIMBOT) {
        BeginCard("Aim teşhisi", cw);
        TextDim("hedef idx %d    toplam %d", hooks::createmove::g_dbg_aim_last_idx,
                hooks::createmove::g_dbg_aim_targets);
        if (hw) {
            float* cva = reinterpret_cast<float*>(hw + sdk::offsets::hw::RVA_CL_VIEWANGLES);
            float dp = hooks::createmove::g_dbg_aim_last_pitch - cva[0];
            float dy = hooks::createmove::g_dbg_aim_last_yaw   - cva[1];
            while (dy >  180.f) dy -= 360.f;
            while (dy < -180.f) dy += 360.f;
            TextDim("görüş %.2f , %.2f", cva[0], cva[1]);
            char b[96];
            snprintf(b, sizeof(b), "delta  %.2f , %.2f", dp, dy);
            Badge(b, (fabsf(dp) + fabsf(dy) < 3.f) ? col::ok : col::danger);
        }
        EndCard();
    }
    ImGui::EndGroup();
}

// =========================================================================
//  Arama — her satırın yeri. row = nullptr ise kartın kendisi vurgulanır.
// =========================================================================
struct Entry { int page, tab; const char* card; const char* row; };
static const Entry INDEX[] = {
    { PG_LEGIT, 0, "LegitBot", nullptr },
    { PG_LEGIT, 0, "LegitBot", "Öncelik" },
    { PG_LEGIT, 0, "LegitBot", "FOV" },
    { PG_LEGIT, 0, "LegitBot", "FOV dairesi" },
    { PG_LEGIT, 0, "LegitBot", "Takım filtresi" },
    { PG_LEGIT, 0, "LegitBot", "Duvar kontrolü" },
    { PG_LEGIT, 0, "LegitBot", "PSilent" },
    { PG_LEGIT, 0, "Hitbox", nullptr },
    { PG_LEGIT, 0, "Hitbox", "Kafa" },
    { PG_LEGIT, 0, "Hitbox", "Göğüs" },
    { PG_LEGIT, 0, "Hitbox", "Mide" },
    { PG_LEGIT, 0, "Hitbox", "Bacak" },
    { PG_LEGIT, 0, "Yumuşatma", nullptr },
    { PG_LEGIT, 0, "Yumuşatma", "Tepki süresi" },
    { PG_LEGIT, 0, "Nokta ve tahmin", "Multipoint" },
    { PG_LEGIT, 0, "Nokta ve tahmin", "Nokta ölçeği" },
    { PG_LEGIT, 0, "Nokta ve tahmin", "Prediction" },
    { PG_LEGIT, 0, "Nokta ve tahmin", "Tahmin ufku" },
    { PG_LEGIT, 1, "Ateş", "Autoshoot" },
    { PG_LEGIT, 1, "Ateş", "Gecikme" },
    { PG_LEGIT, 1, "Ateş", "Atış aralığı" },
    { PG_LEGIT, 1, "Ateş", "Tapping" },
    { PG_LEGIT, 1, "Ateş", "Autoscope" },
    { PG_LEGIT, 1, "AC Bypass", nullptr },
    { PG_LEGIT, 1, "Geri tepme", nullptr },
    { PG_LEGIT, 1, "Geri tepme", "Başlangıç" },
    { PG_LEGIT, 1, "Geri tepme", "Pitch" },
    { PG_LEGIT, 1, "Geri tepme", "Yaw" },
    { PG_LEGIT, 2, "Sayaçlar", nullptr },
    { PG_VIS,   0, "ESP", nullptr },
    { PG_VIS,   0, "ESP", "2D glow kutu" },
    { PG_VIS,   0, "Takım renkleri", nullptr },
    { PG_VIS,   1, "Chams", nullptr },
    { PG_VIS,   1, "Chams", "Efekt" },
    { PG_VIS,   1, "Chams", "Yoğunluk" },
    { PG_VIS,   1, "Test", "Takım filtresiz" },
    { PG_VIS,   2, "Ayak sesi halkaları", nullptr },
    { PG_VIS,   2, "Ayak sesi halkaları", "Min hız" },
    { PG_VIS,   2, "Ayak sesi halkaları", "Halka ömrü" },
    { PG_VIS,   2, "Ayak sesi halkaları", "Yarıçap" },
    { PG_VIS,   2, "Ayak sesi halkaları", "Takım arkadaşları" },
    { PG_VIS,   2, "El bombası yörüngesi", nullptr },
    { PG_VIS,   2, "El bombası yörüngesi", "Havadaki bombalar" },
    { PG_VIS,   2, "El bombası yörüngesi", "Atış önizleme" },
    { PG_VIS,   2, "El bombası yörüngesi", "Sekme sayısı" },
    { PG_VIS,   2, "El bombası yörüngesi", "İniş halkası" },
    { PG_VIS,   3, "Model kaldırma", "Duman" },
    { PG_VIS,   3, "Model kaldırma", "Flashbang" },
    { PG_VIS,   3, "Ekran", "Geri tepme yok" },
    { PG_VIS,   3, "Ekran", "Ban/kick yazısını gizle" },
    { PG_MOVE,  0, "Bunnyhop", nullptr },
    { PG_MOVE,  0, "Bunnyhop", "Otomatik strafe" },
    { PG_MOVE,  0, "3. şahıs kamerası", nullptr },
    { PG_MOVE,  0, "3. şahıs kamerası", "Mesafe" },
    { PG_MISC,  0, "No-Spread (seed)", nullptr },
    { PG_MISC,  0, "No-Spread (seed)", "Eşik" },
    { PG_MISC,  0, "No-Spread (seed)", "Maks. bekleme" },
    { PG_MISC,  0, "No-Spread (seed)", "İnsan payı" },
    { PG_MISC,  0, "No-Spread (seed)", "Seq offset" },
    { PG_MISC,  0, "No-Spread (kendi sunucun)", nullptr },
    { PG_MISC,  0, "Seed durumu", nullptr },
    { PG_SET,   0, "Kısayollar", nullptr },
    { PG_SET,   1, "Motor durumu", nullptr },
};

// Küçük harfe ve Türkçe işaretsiz hale indirger: "Geri Tepme" = "geri tepme",
// "Göğüs" = "gogus". Girdi UTF-8.
static void fold(const char* in, char* out, size_t cap) {
    size_t n = 0;
    while (*in && n + 1 < cap) {
        unsigned char a = (unsigned char)in[0], b = (unsigned char)in[1];
        char c;
        if (a < 0x80) {
            c = (a >= 'A' && a <= 'Z') ? (char)(a + 32) : (char)a;
            in += 1;
        } else {
            c = '?';
            unsigned cp = b ? (((a & 0x1Fu) << 6) | (b & 0x3Fu)) : 0;
            switch (cp) {
                case 0xE7: case 0xC7: c = 'c'; break;               // ç Ç
                case 0xF6: case 0xD6: c = 'o'; break;               // ö Ö
                case 0xFC: case 0xDC: c = 'u'; break;               // ü Ü
                case 0x11F: case 0x11E: c = 'g'; break;             // ğ Ğ
                case 0x131: case 0x130: c = 'i'; break;             // ı İ
                case 0x15F: case 0x15E: c = 's'; break;             // ş Ş
            }
            in += 1;
            while (((unsigned char)*in & 0xC0) == 0x80) ++in;       // devam baytları
        }
        out[n++] = c;
    }
    out[n] = 0;
}

static constexpr int MAX_HITS = 7;
static int search(const char* query, int out[MAX_HITS])
{
    char q[64], t[160], raw[160];
    fold(query, q, sizeof(q));
    char* s = q;
    while (*s == ' ') ++s;
    size_t len = strlen(s);
    while (len && s[len - 1] == ' ') s[--len] = 0;
    if (!len) return 0;

    int n = 0;
    // Önce adında geçenler, sonra yalnızca kart/sayfa adında geçenler.
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < IM_ARRAYSIZE(INDEX) && n < MAX_HITS; ++i) {
            const Entry& e = INDEX[i];
            fold(e.row ? e.row : e.card, t, sizeof(t));
            const bool by_name = strstr(t, s) != nullptr;
            if (pass == 0 ? !by_name : by_name) continue;
            if (pass == 1) {
                snprintf(raw, sizeof(raw), "%s %s", NAV[e.page].title, e.card);
                fold(raw, t, sizeof(t));
                if (!strstr(t, s)) continue;
            }
            out[n++] = i;
        }
    return n;
}

static char g_query[48] = "";
static int  g_hit_sel   = 0;
static bool g_results_hovered = false;

static void open_entry(int i) {
    const Entry& e = INDEX[i];
    go(e.page, e.tab);
    FocusOn(e.card, e.row);
    g_query[0] = 0;
    g_hit_sel = 0;
    ImGui::SetWindowFocus("##cs16_menu");
}

// Kutuyu çizer; sonuç listesi en üstte kalsın diye ayrıca draw_results ile
// en son çizilir. Dönüş: kutu odakta mı.
static bool draw_search(ImVec2 p, float w)
{
    const float h = 28.f;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const bool chord = ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F);
    ImGui::SetCursorScreenPos(ImVec2(p.x + 27.f, p.y));
    if (chord) ImGui::SetKeyboardFocusHere();

    static float glow = 0.f;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), col::sidebar, h * 0.5f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), mix(col::card_line, col::accent, glow), h * 0.5f, 0, 1.f);
    DrawIcon(dl, IC_SEARCH, ImVec2(p.x + 15.f, p.y + h * 0.5f), 6.f, mix(col::text_dim, col::accent, glow), 1.4f);

    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.f, (h - ImGui::GetTextLineHeight()) * 0.5f));
    ImGui::SetNextItemWidth(w - 38.f);
    if (ImGui::InputTextWithHint("##ara", "Ara (Ctrl+F)", g_query, sizeof(g_query))) g_hit_sel = 0;
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    bool active = ImGui::IsItemActive();
    float step = ImGui::GetIO().DeltaTime * 14.f;
    glow += ((active ? 1.f : 0.f) - glow) * (step > 1.f ? 1.f : step);

    if (active || ImGui::IsItemDeactivated()) {
        int hits[MAX_HITS], n = search(g_query, hits);
        if (n > 0) {
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) g_hit_sel = (g_hit_sel + 1) % n;
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))   g_hit_sel = (g_hit_sel + n - 1) % n;
            if (g_hit_sel >= n) g_hit_sel = 0;
            if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) open_entry(hits[g_hit_sel]);
        }
    }
    return active;
}

static void draw_results(ImVec2 p, float w, bool active)
{
    if (!g_query[0] || (!active && !g_results_hovered)) { g_results_hovered = false; return; }

    int hits[MAX_HITS], n = search(g_query, hits);
    const float rh = 40.f;
    ImGui::SetCursorScreenPos(p);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(col::input));
    ImGui::PushStyleColor(ImGuiCol_Border,  v4(col::track));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5.f, 5.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, 0.f));
    ImGui::BeginChild("##sonuc", ImVec2(w, (n ? n * rh : rh) + 10.f), ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    int clicked = -1;
    if (!n) dl->AddText(ImVec2(p.x + 14.f, p.y + 16.f), col::text_dim, "Sonuç yok");
    for (int i = 0; i < n; ++i) {
        const Entry& e = INDEX[hits[i]];
        ImVec2 a = ImGui::GetCursorScreenPos();
        float  iw = ImGui::GetContentRegionAvail().x;
        ImGui::PushID(i);
        ImGui::InvisibleButton("##h", ImVec2(iw, rh));
        ImGui::PopID();
        if (ImGui::IsItemHovered()) g_hit_sel = i;
        if (ImGui::IsItemClicked()) clicked = hits[i];
        if (g_hit_sel == i)
            dl->AddRectFilled(a, ImVec2(a.x + iw, a.y + rh), fade(col::accent, 0.16f), 6.f);
        dl->AddText(ImVec2(a.x + 9.f, a.y + 5.f), col::text, e.row ? e.row : e.card);
        char where[128];
        snprintf(where, sizeof(where), "%s / %s%s%s", NAV[e.page].title, NAV[e.page].tabs[e.tab],
                 e.row ? " / " : "", e.row ? e.card : "");
        ImGui::PushFont(font_small);
        dl->AddText(ImVec2(a.x + 9.f, a.y + 22.f), col::text_faint, where);
        ImGui::PopFont();
    }
    g_results_hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    if (clicked >= 0) { open_entry(clicked); g_results_hovered = false; }
}

// =========================================================================
//  Simge çubuğu
// =========================================================================
static void draw_sidebar()
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetWindowPos();
    const float  h = ImGui::GetWindowHeight();

    // --- marka: sağa yatık yazı, üstten alta açık→koyu mavi ---
    ImGui::PushFont(font_brand);
    ImVec2 ts = ImGui::CalcTextSize(BRAND);
    ImVec2 bp(o.x + (SIDE_W - ts.x) * 0.5f, o.y + 23.f);
    const int v0 = dl->VtxBuffer.Size;
    BoldText(dl, bp, IM_COL32_WHITE, BRAND);
    for (int i = v0; i < dl->VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        float t = clamp01((v.pos.y - bp.y) / ts.y);
        v.pos.x += (0.5f - t) * ts.y * 0.22f;
        v.col = mix(IM_COL32(0x9C,0xCE,0xFF,0xFF), IM_COL32(0x1E,0x74,0xE8,0xFF), t);
    }
    ImGui::PopFont();

    // --- gezinme ---
    const float bw = 52.f, bh = 46.f, pitch = 54.f, top = 72.f;
    int slot = 0, sel_slot = 0;
    for (int i = 0; i < PG_COUNT; ++i) {
        if (!page_visible(i)) continue;
        ImVec2 p(o.x + (SIDE_W - bw) * 0.5f, o.y + top + slot * pitch);
        ImGui::SetCursorScreenPos(p);
        ImGui::PushID(i);
        ImGui::InvisibleButton("##nav", ImVec2(bw, bh));
        if (ImGui::IsItemClicked()) go(i, g_tab[i]);
        bool hv = ImGui::IsItemHovered();
        float sa = Anim("##s", g_page == i, 15.f);
        float ha = Anim("##h", hv, 18.f);
        ImGui::PopID();
        dl->AddRectFilled(p, ImVec2(p.x + bw, p.y + bh),
                          fade(col::input, sa > ha * 0.55f ? sa : ha * 0.55f), 9.f);
        DrawIcon(dl, NAV[i].ic, ImVec2(p.x + bw * 0.5f, p.y + bh * 0.5f), 9.5f,
                 mix(mix(col::text_dim, col::text, ha), col::accent, sa), 1.6f);
        if (hv) {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(9.f, 6.f));
            ImGui::SetTooltip("%s", NAV[i].title);
            ImGui::PopStyleVar();
        }
        if (g_page == i) sel_slot = slot;
        ++slot;
    }

    // seçili sayfaya kayan çubuk
    static float bar = 0.f;
    float step = ImGui::GetIO().DeltaTime * 16.f;
    bar += (sel_slot - bar) * (step > 1.f ? 1.f : step);
    float by = o.y + top + bar * pitch + bh * 0.5f;
    dl->AddRectFilled(ImVec2(o.x, by - 11.f), ImVec2(o.x + 3.f, by + 11.f), col::accent, 1.5f);

    // --- alt durum ---
    const float sy = o.y + h - 66.f;
    if (sy > o.y + top + slot * pitch - 8.f) {
        const bool ig = in_game();
        const char* st = ig ? "OYUNDA" : "MENÜDE";
        dl->AddLine(ImVec2(o.x + 14.f, sy), ImVec2(o.x + SIDE_W - 14.f, sy), col::card_line, 1.f);
        ImGui::PushFont(font_small);
        const char* t = "DURUM";
        dl->AddText(ImVec2(o.x + (SIDE_W - ImGui::CalcTextSize(t).x) * 0.5f, sy + 12.f), col::text_faint, t);
        ImGui::PopFont();
        BoldText(dl, ImVec2(o.x + (SIDE_W - ImGui::CalcTextSize(st).x) * 0.5f, sy + 29.f),
                 ig ? col::ok : col::warn, st);
    }
}

// =========================================================================
//  Başlık: sayfa adı, sekmeler, arama, kapat düğmesi
// =========================================================================
static bool draw_header(ImVec2 o, float w, bool* open, ImVec2* results_at, float* search_w)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const NavDef& nav = NAV[g_page];
    const float mid = o.y + HEAD_H * 0.5f;

    ImGui::PushFont(font_title);
    ImVec2 ts = ImGui::CalcTextSize(nav.title);
    BoldText(dl, ImVec2(o.x + 20.f, mid - ts.y * 0.5f), col::text, nav.title);
    ImGui::PopFont();

    float x = o.x + 20.f + ts.x + 22.f;
    for (int i = 0; i < MAX_TABS && nav.tabs[i]; ++i) {
        const float th = 26.f, tw = ImGui::CalcTextSize(nav.tabs[i]).x + 22.f;
        ImVec2 p(x, mid - th * 0.5f);
        ImGui::SetCursorScreenPos(p);
        ImGui::PushID(g_page * MAX_TABS + i);
        ImGui::InvisibleButton("##tab", ImVec2(tw, th));
        if (ImGui::IsItemClicked()) go(g_page, i);
        float sa = Anim("##s", g_tab[g_page] == i, 15.f);
        float ha = Anim("##h", ImGui::IsItemHovered(), 18.f);
        ImGui::PopID();
        dl->AddRectFilled(p, ImVec2(p.x + tw, p.y + th), fade(col::input, sa), 6.f);
        if (sa > 0.01f) {
            float half = (tw * 0.5f - 9.f) * sa, cx = p.x + tw * 0.5f;
            dl->AddRectFilled(ImVec2(cx - half, p.y + th - 2.f), ImVec2(cx + half, p.y + th), col::accent, 1.f);
        }
        dl->AddText(ImVec2(p.x + 11.f, mid - ImGui::GetTextLineHeight() * 0.5f - 1.f),
                    mix(col::text_dim, col::text, sa > ha ? sa : ha), nav.tabs[i]);
        x += tw + 4.f;
    }

    // kapat
    const float bs = 30.f, bx = o.x + w - 14.f - bs;
    ImGui::SetCursorScreenPos(ImVec2(bx, mid - bs * 0.5f));
    // Bırakınca kapanır: basınca kapansaydı "fare bırakıldı" iletisi menüye hiç ulaşmazdı.
    if (ImGui::InvisibleButton("##pwr", ImVec2(bs, bs))) *open = false;
    bool  hv = ImGui::IsItemHovered();
    float ha = Anim("##pwr_a", hv, 18.f);
    dl->AddRectFilled(ImVec2(bx, mid - bs * 0.5f), ImVec2(bx + bs, mid + bs * 0.5f),
                      fade(col::danger, 0.16f * ha), 8.f);
    DrawIcon(dl, IC_POWER, ImVec2(bx + bs * 0.5f, mid), 7.5f, mix(col::text_dim, col::danger, ha), 1.6f);
    if (hv) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(9.f, 6.f));
        ImGui::SetTooltip("Menüyü kapat (INSERT)");
        ImGui::PopStyleVar();
    }

    // arama: sekmelerden kalan yere sığar
    float sw = bx - 12.f - (x + 10.f);
    if (sw > 200.f) sw = 200.f;
    bool active = false;
    if (sw >= 110.f) {
        ImVec2 sp(bx - 12.f - sw, mid - 14.f);
        active = draw_search(sp, sw);
        *search_w = sw < 200.f ? 200.f : sw;
        *results_at = ImVec2(sp.x + sw - *search_w, sp.y + 34.f);
    }
    dl->AddLine(ImVec2(o.x, o.y + HEAD_H), ImVec2(o.x + w, o.y + HEAD_H), col::card_line, 1.f);
    return active;
}

// =========================================================================
//  Ana çizim
// =========================================================================
void draw_menu(bool* open)
{
    ImGuiIO& io = ImGui::GetIO();
    static bool was_open = false;
    if (*open != was_open) {
        // Menü kapalıyken tuş/fare iletileri ImGui'ye gelmiyor; basılı kalmış
        // görünen girişleri temizle.
        io.ClearInputKeys();
        io.ClearInputMouse();
        if (!*open) { ImGui::SetWindowFocus(nullptr); g_query[0] = 0; }
        was_open = *open;
    }

    float dt = io.DeltaTime > 0.05f ? 0.05f : io.DeltaTime;
    g_vis = clamp01(g_vis + (*open ? dt / 0.30f : -dt / 0.18f));
    if (g_vis <= 0.f) return;
    g_page_vis = clamp01(g_page_vis + dt / 0.22f);
    if (g_focus.left > 0.f) g_focus.left -= dt;

    draw_backdrop(ease_out(g_vis));

    const ImVec2 d = io.DisplaySize;
    ImVec2 mx(d.x - 16.f, d.y - 16.f);
    if (mx.x < 320.f) mx.x = 320.f;
    if (mx.y < 240.f) mx.y = 240.f;
    ImVec2 mn(mx.x < 700.f ? mx.x : 700.f, mx.y < 460.f ? mx.y : 460.f);
    ImGui::SetNextWindowSizeConstraints(mn, mx);
    ImGui::SetNextWindowSize(ImVec2(WIN_W, WIN_H), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(d.x * 0.5f, d.y * 0.5f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, v4(col::content));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, 0.f));

    if (ImGui::Begin("##cs16_menu", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
        g_center = ImVec2(wp.x + ws.x * 0.5f, wp.y + ws.y * 0.5f);

        dl->AddRectFilled(wp, ImVec2(wp.x + SIDE_W, wp.y + ws.y), col::sidebar,
                          10.f, ImDrawFlags_RoundCornersLeft);
        draw_sidebar();

        const ImVec2 co(wp.x + SIDE_W, wp.y);
        const float  cwid = ws.x - SIDE_W;
        ImVec2 res_at;
        float  res_w = 0.f;
        const bool searching = draw_header(co, cwid, open, &res_at, &res_w);

        // ---------------- alt bilgi ----------------
        ImGui::PushFont(font_small);
        const float fy = wp.y + ws.y - FOOT_H + (FOOT_H - ImGui::GetTextLineHeight()) * 0.5f - 2.f;
        dl->AddText(ImVec2(co.x + 20.f, fy), col::text_dim, "INS - Menü");
        const char* rt = "F12 - DLL'i kaldır";
        dl->AddText(ImVec2(co.x + cwid - 20.f - ImGui::CalcTextSize(rt).x, fy), col::text_dim, rt);
        ImGui::PopFont();

        // ---------------- kartlar ----------------
        ImGui::SetCursorScreenPos(ImVec2(co.x + PAD, co.y + HEAD_H + 1.f));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.f, 8.f));
        ImGui::BeginChild("##body", ImVec2(cwid - PAD * 2.f + 8.f, ws.y - HEAD_H - FOOT_H - 1.f), 0, 0);
        if (g_scroll_top) { ImGui::SetScrollY(0.f); g_scroll_top = false; }

        // Kaydırma çubuğuna sağda 8px ayrılı; çıkınca kartlar daralmaz.
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + PAD);
        const float cw = floorf((ImGui::GetWindowWidth() - 8.f - GAP) * 0.5f);
        SL = cw - 182.f;
        SL = SL > 150.f ? 150.f : (SL < 92.f ? 92.f : SL);
        switch (g_page) {
        case PG_HOME:  page_home(cw);                    break;
        case PG_AIM:   page_aimbot(cw);                  break;
        case PG_LEGIT: page_legit(cw, g_tab[PG_LEGIT]);  break;
        case PG_VIS:   page_visuals(cw, g_tab[PG_VIS]);  break;
        case PG_MOVE:  page_movement(cw);                break;
        case PG_MISC:  page_misc(cw);                    break;
        case PG_SET:   page_settings(cw, g_tab[PG_SET]); break;
        default: break;
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        if (res_w > 0.f) draw_results(res_at, res_w, searching);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

} // namespace ui
