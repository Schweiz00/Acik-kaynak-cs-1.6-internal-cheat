// =========================================================================
//  Frame hook via SDL_GL_SwapWindow IAT slot in hw.dll  +  ImGui ESP.
//
//  Hook:  hw.dll IAT slot SDL_GL_SwapWindow  (RVA 0x11C318)
//  ESP:   entity loop, W2S projeksiyon, T/CT renk, health bar
// =========================================================================
#include "hooks.h"
#include "../core/logger.h"
#include "../sdk/offsets.h"
#include "../sdk/interfaces.h"
#include "../features/cheats.h"
#include "../features/nospread.h"
#include "../sdk/playerinfo.h"
#include "../sdk/entity_life.h"
#include "../sdk/localview.h"
#include "../sdk/bodyvis.h"
#include "../features/footsteps.h"
#include "../features/nadepredict.h"
#include "../ui/ui.h"

#include <windows.h>
#include <gl/GL.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <imgui.h>
#include <backends/imgui_impl_opengl2.h>
#include <backends/imgui_impl_win32.h>

#pragma comment(lib, "opengl32.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

// chams debug sayaçları (studio_chams.cpp)
namespace hooks::chams { extern int g_dbg_calls; extern int g_dbg_hits; }

// aimbot debug (cl_createmove.cpp) — hesaplanan hedef açısı vs gerçek görüş açısı
namespace hooks::createmove {
    extern int   g_dbg_aim_last_idx;
    extern int   g_dbg_aim_targets;
    extern float g_dbg_aim_last_pitch;
    extern float g_dbg_aim_last_yaw;
    // seed-senkron no-spread
    extern unsigned int g_dbg_seed;
    extern int          g_dbg_seed_byte;
    extern float        g_dbg_seed_x;
    extern float        g_dbg_seed_y;
    extern int          g_dbg_seed_passed;
    extern int          g_dbg_seed_blocked;
    extern int          g_dbg_seed_hold;
    extern bool         g_dbg_seed_ok;
}

namespace hooks::wgl {

using Fn_SwapWindow = void(__cdecl*)(void* window);

static Fn_SwapWindow  o_SwapWindow = nullptr;
static Fn_SwapWindow* g_iat_slot   = nullptr;

static WNDPROC o_wndproc   = nullptr;
static HWND    g_hwnd      = nullptr;
static bool    g_imgui_up  = false;
static bool    g_menu_open = true;

// Kaldırma: ImGui yalnız oyun thread'inde kapatılır (kare ortasında başka
// thread'den silinirse oyun çöker).
static std::atomic<bool> g_unload{false};
static std::atomic<bool> g_unloaded{false};

// Debug sayaçları (son frame)
int     g_dbg_scanned = 0;
int     g_dbg_has_model = 0;
int     g_dbg_has_health = 0;
int     g_dbg_w2s_ok = 0;
int     g_dbg_last_mdl = 0;
int     g_dbg_last_hp  = 0;
int     g_dbg_last_team = 0;

// =========================================================================
//  Dünya → ekran
//
//  Kamera, V_CalcRefdef'in o kare gerçekten kullandığı konum ve açıdır
//  (sdk::localview::camera): geri tepme, izleyici modu, 3. şahıs ve kamera
//  sabitleme kendiliğinden hesaba girer. Vektörler kare başına bir kez kurulur.
// =========================================================================
struct Projector {
    float org[3], fwd[3], right[3], up[3];
    float cx, cy, scale;

    Projector(const float o[3], const float a[3], float fov, float sw, float sh) {
        const float DEG = 3.14159265f / 180.f;
        const float sp = sinf(a[0]*DEG), cp = cosf(a[0]*DEG);
        const float sy = sinf(a[1]*DEG), cy_ = cosf(a[1]*DEG);
        const float sr = sinf(a[2]*DEG), cr = cosf(a[2]*DEG);
        for (int k = 0; k < 3; ++k) org[k] = o[k];
        fwd[0]   = cp*cy_;             fwd[1]   = cp*sy;              fwd[2]   = -sp;
        right[0] = -sr*sp*cy_ + cr*sy; right[1] = -sr*sp*sy - cr*cy_; right[2] = -sr*cp;
        up[0]    =  cr*sp*cy_ + sr*sy; up[1]    =  cr*sp*sy - sr*cy_; up[2]    =  cr*cp;
        cx = sw * 0.5f;
        cy = sh * 0.5f;
        scale = cx / tanf(fov * 0.5f * DEG);
    }

    // Nokta kameranın önündeyse true. Ekran dışına düşen nokta da geçerlidir:
    // dibindeki düşmanın ayağı ekrandan taşınca kutu kaybolmasın.
    bool operator()(const float* w, float* sx, float* sy) const {
        const float d[3] = { w[0]-org[0], w[1]-org[1], w[2]-org[2] };
        const float f = d[0]*fwd[0] + d[1]*fwd[1] + d[2]*fwd[2];
        if (f < 1.f) return false;
        *sx = cx + (d[0]*right[0] + d[1]*right[1] + d[2]*right[2]) * scale / f;
        *sy = cy - (d[0]*up[0]    + d[1]*up[1]    + d[2]*up[2])    * scale / f;
        return true;
    }

    // Nişangâhtan `deg` derece sapan yönlerin çizdiği dairenin yarıçapı.
    float cone_radius(float deg) const { return tanf(deg * 3.14159265f / 180.f) * scale; }
};

// Gövde glow'u — katman sayısı 4'ten 2'ye indirildi. Yuvarlak köşeli
// dikdörtgen her köşede yay üretir; OpenGL2 backend'inde üretilen üçgen
// sayısı doğrudan kare süresine yansıyor. Görünüm neredeyse aynı.
static void esp_draw_glow(ImDrawList* dl, float l, float t, float r, float b,
                          int R, int G, int B, float rounding) {
    dl->AddRectFilled(ImVec2(l, t), ImVec2(r, b), IM_COL32(R, G, B, 55), rounding);
    for (int k = 1; k <= 2; ++k) {
        float e = k * 3.0f;
        int   a = 95 - k * 32;
        dl->AddRect(ImVec2(l - e, t - e), ImVec2(r + e, b + e),
                    IM_COL32(R, G, B, a), rounding + e,
                    ImDrawFlags_RoundCornersAll, 2.0f);
    }
}

// =========================================================================
//  ESP — kare başına yapılan iş SABİT tutulur.
//
//  Eski sürümdeki takılmaların kaynağı, her frame her slot için yapılan
//  MOTOR çağrılarıydı:
//    * 32 × pfnGetPlayerInfo  (isim/model)
//    * görünen her düşman için bir PM_TraceLine (BSP'de ışın izleme)
//  Düşman yaklaşıp kutular çizilmeye başlayınca trace sayısı artıyor,
//  kare süresi sıçrıyordu — hissedilen 1-2 ms'lik takılma buydu.
//
//  Şimdi:
//    * isim/takım   → sdk::pinfo önbelleği (slot başına ~4 Hz, 8 çağrı/frame)
//    * görünürlük   → slot başına ~30 Hz, kare başına en fazla TRACES_PER_FRAME
//    * etiket metni → sadece isim/takım değişince kurulur (gen sayacı)
//    * can yazısı   → hazır tablo, sıcak döngüde snprintf yok
//    * hw.dll       → bir kez çözülür, her frame loader kilidine girilmez
//    * çizim        → ayrı overlay penceresi yerine arka plan çizim listesi
//
//  Harita değişince (cls.state düşer ya da entity dizisi taşınır) tüm
//  önbellek ANINDA sıfırlanır → eski kutular ekranda asılı kalmaz.
// =========================================================================
struct EspSlot {
    sdk::bodyvis::Scan body;   // yeşil/kırmızı taraması
    unsigned label_gen;     // pinfo.gen ile eşleşmezse etiketi yeniden kur
    float    label_w;       // önceden ölçülmüş metin genişliği
    char     label[64];
};
static EspSlot g_slot[33];

static constexpr int TRACES_PER_FRAME = 32;

static void esp_reset_slots() {
    for (EspSlot& s : g_slot) s = EspSlot{};
    sdk::pinfo::reset();
    features::footsteps::reset();
    features::nadepredict::reset();
}

// "0".."100" — can yazısını sıcak döngüde snprintf'siz vermek için.
static const char* hp_text(int v) {
    static char tbl[101][4];
    static bool init = false;
    if (!init) {
        for (int k = 0; k <= 100; ++k) snprintf(tbl[k], sizeof(tbl[k]), "%d", k);
        init = true;
    }
    return (v >= 0 && v <= 100) ? tbl[v] : "";
}

static void draw_esp()
{
    using namespace sdk::offsets::hw;

    g_dbg_scanned = g_dbg_has_model = g_dbg_has_health = g_dbg_w2s_ok = 0;

    // hw.dll süreç boyunca yüklü kalır — her frame GetModuleHandle çağırma
    // (loader kilidine girer).
    static uintptr_t s_hw = 0;
    if (!s_hw) s_hw = (uintptr_t)GetModuleHandleA("hw.dll");
    const uintptr_t hw = s_hw;
    if (!hw) return;

    const double now = ImGui::GetTime();
    sdk::pinfo::begin_frame(now);
    int trace_budget = TRACES_PER_FRAME;

    const int cls_state = *reinterpret_cast<int*>(hw + RVA_CLS_STATE);
    auto* ents = *reinterpret_cast<uint8_t**>(hw + RVA_CL_ENTITIES_PTR);

    // --- harita / bağlantı değişimi: hayalet kutuları anında temizle ---
    static int      s_last_cls  = -1;
    static uint8_t* s_last_ents = nullptr;

    if (cls_state != 5) {
        if (s_last_cls == 5) esp_reset_slots();
        s_last_cls  = cls_state;
        s_last_ents = nullptr;
        return;
    }
    if (ents != s_last_ents) {
        esp_reset_slots();
        s_last_ents = ents;
    }
    s_last_cls = 5;

    if (!ents) return;

    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float sw = disp.x, sh = disp.y;
    if (sw < 1.f || sh < 1.f) return;

    const int local_idx = *reinterpret_cast<int*>(hw + RVA_CL_PLAYERNUM) + 1;

    // Bu karede çizilen kamera. V_CalcRefdef kancası takılamadıysa yerel
    // oyuncudan hesaplanır.
    float cam[3], va[3];
    if (!sdk::localview::camera(cam, va)) {
        auto*  lbase = ents + (size_t)local_idx * 3000;
        const float* lo  = reinterpret_cast<const float*>(lbase + entity::origin);
        const float* vr  = reinterpret_cast<const float*>(hw + RVA_CL_VIEWANGLES);
        const float* pa  = reinterpret_cast<const float*>(hw + RVA_CL_PUNCHANGLE);
        const bool ducked = *reinterpret_cast<int*>(lbase + entity::curstate_usehull) == 1;
        cam[0] = lo[0]; cam[1] = lo[1];
        cam[2] = lo[2] + sdk::localview::eye_height(hw, ducked);
        va[0]  = vr[0] + pa[0]; va[1] = vr[1] + pa[1]; va[2] = 0.f;
    }
    const Projector w2s(cam, va, sdk::localview::fov(), sw, sh);

    // Yeşil = vurulabilir. Yaşarken kameradan değil gözden bakılır: 3. şahısta
    // kamera köşenin ardını görür, mermi görmez.
    float see[3] = { cam[0], cam[1], cam[2] };
    const uint8_t* me = ents + (size_t)local_idx * 3000;
    if (*reinterpret_cast<const int*>(me + entity::curstate_movetype) == 3) {
        const float* lo = reinterpret_cast<const float*>(me + entity::origin);
        const bool ducked = *reinterpret_cast<const int*>(me + entity::curstate_usehull) == 1;
        see[0] = lo[0];
        see[1] = lo[1];
        see[2] = lo[2] + sdk::localview::eye_height(hw, ducked);
    }

    // Takım renkleri döngü dışında bir kez hesaplanır.
    const ImU32 c_t = ImGui::ColorConvertFloat4ToU32(
        ImVec4(cheats::g.col_t[0],  cheats::g.col_t[1],
               cheats::g.col_t[2],  cheats::g.col_t[3]));
    const ImU32 c_ct = ImGui::ColorConvertFloat4ToU32(
        ImVec4(cheats::g.col_ct[0], cheats::g.col_ct[1],
               cheats::g.col_ct[2], cheats::g.col_ct[3]));

    // Takımını bildirmeyen modlarda oyuncu sarı çizilir.
    auto team_color = [&](int t) {
        return t == 1 ? c_t : t == 2 ? c_ct : IM_COL32(255, 205, 60, 255);
    };

    // Arka plan çizim listesi: pencere durum makinesi, stil yığını ve
    // clip-rect işi her frame'den kalkar.
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    if (cheats::g.esp)
    {
        for (int i = 1; i <= 32; ++i) {
            if (i == local_idx) continue;

            auto*    ent = ents + (size_t)i * 3000;
            EspSlot& S   = g_slot[i];
            g_dbg_scanned++;

            const int mdl = *reinterpret_cast<int*>(ent + entity::curstate_modelindex);
            if (mdl == 0) continue;
            g_dbg_has_model++;
            g_dbg_last_mdl = mdl;

            const int effects = *reinterpret_cast<int*>(ent + entity::curstate_effects);
            if (effects & entity::EF_NODRAW) continue;

            // Ceset ve PVS dışında kalmış bayat slot çizilmez.
            if (sdk::player_dead(hw, i, ent)) continue;
            if (!sdk::player_net_fresh(hw, ent, 2.5f)) continue;

            float* const o = reinterpret_cast<float*>(ent + entity::origin);

            // --- isim / takım: önbellekten (burada motor çağrısı YOK) ---
            const sdk::pinfo::Info& pi = sdk::pinfo::get(hw, i);
            if (!pi.valid) continue;
            const int team = pi.team;
            g_dbg_last_team = team;

            if (S.label_gen != pi.gen) {
                S.label_gen = pi.gen;
                snprintf(S.label, sizeof(S.label), "%s%.40s",
                         team == 1 ? "[T] " : team == 2 ? "[CT] " : "", pi.name);
                S.label_w = ImGui::CalcTextSize(S.label).x;
            }

            // Birinci şahıstan izlenen oyuncu: kamera onun içinde.
            const float cdx = o[0] - cam[0], cdy = o[1] - cam[1];
            if (cdx*cdx + cdy*cdy < 16.f*16.f && fabsf(o[2] - cam[2]) < 40.f) continue;

            // origin gövdenin ortasıdır. Ayakta hull ±36; çömelince origin 18
            // iner, ayak -18'de, baş +28'dedir.
            const bool crouched =
                *reinterpret_cast<int*>(ent + entity::curstate_usehull) == 1;
            const float feet[3] = { o[0], o[1], o[2] - (crouched ? 18.f : 36.f) };
            const float head[3] = { o[0], o[1], o[2] + (crouched ? 28.f : 36.f) };

            float fx, fy, hx, hy;
            if (!w2s(feet, &fx, &fy) || !w2s(head, &hx, &hy)) continue;

            const float h_px = fy - hy;
            if (h_px < 4.f) continue;
            const float w_px     = h_px * (crouched ? 0.38f * 72.f / 46.f : 0.38f);
            const float cx       = (fx + hx) * 0.5f;
            const float left     = cx - w_px * 0.5f;
            const float right    = cx + w_px * 0.5f;
            const float rounding = (h_px * 0.2f < 12.f) ? h_px * 0.2f : 12.f;

            // Tamamı ekran dışındaysa çizme.
            if (right < 0.f || left > sw || fy < 0.f || hy > sh) continue;
            g_dbg_w2s_ok++;

            const ImU32 col = team_color(team);

            // --- görünürlük: modelin gerçek hitbox noktalarına göre ---
            if (cheats::g.esp_vis_glow) {
                sdk::bodyvis::update(hw, see, ent, o, crouched, i, now, trace_budget, S.body);
                if (S.body.vis) esp_draw_glow(dl, left, hy, right, fy,  60, 255,  60, rounding);
                else            esp_draw_glow(dl, left, hy, right, fy, 255,  45,  45, rounding);
            }

            // --- kutu ---
            dl->AddRect(ImVec2(left, hy), ImVec2(right, fy), col,
                        rounding, ImDrawFlags_RoundCornersAll, 1.5f);

            // --- can barı ---
            const int health = *reinterpret_cast<int*>(ent + entity::curstate_health);
            if (health > 0 && health <= 100) {
                g_dbg_has_health++;
                g_dbg_last_hp = health;
                const float bar_h = (health / 100.f) * h_px;
                dl->AddRectFilled(ImVec2(left - 5.f, fy - bar_h),
                                  ImVec2(left - 3.f, fy), IM_COL32(50, 220, 50, 230));
                dl->AddRect(ImVec2(left - 5.f, hy), ImVec2(left - 3.f, fy),
                            IM_COL32(0, 0, 0, 160), 0.f, 0, 1.f);
                dl->AddText(ImVec2(left - 24.f, hy - 2.f),
                            IM_COL32(230, 230, 230, 255), hp_text(health));
            }

            // --- isim etiketi (genişlik önbellekli) ---
            dl->AddText(ImVec2(cx - S.label_w * 0.5f, hy - 15.f), col, S.label);

            // --- snapline (kutu rengi, alfa 0x50) ---
            dl->AddLine(ImVec2(sw * 0.5f, sh), ImVec2(fx, fy),
                        (col & 0x00FFFFFFu) | 0x50000000u, 1.f);
        }
    }

    // =====================================================================
    //  DUNYA EFEKTLERI — ayak sesi halkalari ve el bombasi yorungeleri.
    //  Hesap kendi modullerinde dunya uzayinda yapilir; burada sadece
    //  ekrana yansitip ciziyoruz (w2s zaten burada).
    // =====================================================================
    features::footsteps::update(hw, now);
    features::nadepredict::update(hw, now);

    // ---- ayak sesi halkalari: yerde genisleyip solan cember ----
    if (cheats::g.footsteps) {
        const int SEG = 20;
        for (int i = 0, n = features::footsteps::count(); i < n; ++i) {
            const features::footsteps::Ring& r = features::footsteps::get(i);

            const float rad = cheats::g.footstep_radius * r.age01;
            const float a   = 1.f - r.age01;
            const ImU32 base = team_color(r.team);
            const ImU32 col  = (base & 0x00FFFFFFu) |
                               ((ImU32)(a * 210.f) << IM_COL32_A_SHIFT);

            ImVec2 pts[SEG];
            bool ok = true;
            for (int k = 0; k < SEG; ++k) {
                const float th = (float)k / (float)SEG * 6.28318531f;
                const float w[3] = { r.pos[0] + cosf(th) * rad,
                                     r.pos[1] + sinf(th) * rad,
                                     r.pos[2] };
                float sx, sy;
                if (!w2s(w, &sx, &sy)) { ok = false; break; }
                pts[k] = ImVec2(sx, sy);
            }
            if (ok) dl->AddPolyline(pts, SEG, col, ImDrawFlags_Closed, 2.0f);
        }
    }

    // ---- el bombasi yorungeleri ----
    {
        using namespace features::nadepredict;
        for (int i = 0, n = count(); i < n; ++i) {
            const Path& P = get(i);
            if (P.n < 2) continue;

            ImU32 col;
            switch (P.kind) {
                case K_SMOKE: col = IM_COL32(190, 190, 200, 230); break;
                case K_FLASH: col = IM_COL32(255, 238, 120, 230); break;
                case K_HE:    col = IM_COL32(255, 110,  60, 230); break;
                case K_PREVIEW: col = IM_COL32(120, 220, 255, 230); break;
                default:      col = IM_COL32(200, 200, 255, 230); break;
            }

            float px = 0.f, py = 0.f;
            bool have_prev = false;
            for (int k = 0; k < P.n; ++k) {
                float sx, sy;
                if (!w2s(P.pts[k], &sx, &sy)) {
                    have_prev = false;
                    continue;
                }
                if (have_prev) {
                    // Ilk carpmadan SONRASI yaklasiktir -> daha sonuk ciz.
                    const bool approx = (P.first_hit >= 0 && k > P.first_hit);
                    const ImU32 c = approx
                        ? ((col & 0x00FFFFFFu) | ((ImU32)90 << IM_COL32_A_SHIFT))
                        : col;
                    dl->AddLine(ImVec2(px, py), ImVec2(sx, sy), c, approx ? 1.4f : 2.2f);
                }
                px = sx; py = sy; have_prev = true;
            }

            // ilk carpma noktasi — en guvenilir bilgi
            if (P.first_hit >= 0 && P.first_hit < P.n) {
                float hx, hy;
                if (w2s(P.pts[P.first_hit], &hx, &hy)) {
                    dl->AddCircleFilled(ImVec2(hx, hy), 3.5f, col, 10);
                }
            }

            // inis halkasi (dunya uzayinda, zemine yatik)
            if (P.has_land && cheats::g.nade_landing_ring) {
                const int SEG = 18;
                ImVec2 rp[SEG];
                bool ok = true;
                for (int k = 0; k < SEG; ++k) {
                    const float th = (float)k / (float)SEG * 6.28318531f;
                    const float w[3] = { P.land[0] + cosf(th) * 24.f,
                                         P.land[1] + sinf(th) * 24.f,
                                         P.land[2] + 1.f };
                    float sx, sy;
                    if (!w2s(w, &sx, &sy)) { ok = false; break; }
                    rp[k] = ImVec2(sx, sy);
                }
                if (ok) dl->AddPolyline(rp, SEG, col, ImDrawFlags_Closed, 1.8f);
            }
        }
    }

    // --- FOV dairesi: ayar koninin YARIM açısıdır (nişangâhtan sapma) ---
    auto fov_circle = [&](float deg, ImU32 color) {
        if (deg < 80.f)
            dl->AddCircle(ImVec2(sw * 0.5f, sh * 0.5f), w2s.cone_radius(deg), color, 64, 1.2f);
    };
    if (cheats::g.aimbot && cheats::g.aim_fov_circle && !cheats::g.legitbot)
        fov_circle(cheats::g.aimbot_fov, IM_COL32(255, 200, 50, 180));
    if (cheats::g.legitbot && cheats::g.lgt_fov_circle)
        fov_circle(cheats::g.lgt_fov, IM_COL32(120, 255, 160, 180));
}

// =========================================================================
//  WndProc subclass
// =========================================================================
static LRESULT CALLBACK hk_wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    // Bit 30: tuş zaten basılıydı (otomatik tekrar) — basılı tutunca açılıp kapanmasın.
    if (m == WM_KEYDOWN && w == VK_INSERT && !(l & (1 << 30))) g_menu_open = !g_menu_open;
    if (g_menu_open) {
        if (ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return 1;
        // Arama kutusuna yazılanlar oyunun tuş atamalarını tetiklemesin. Tuş
        // bırakma iletileri geçer; yoksa oyunda basılı kalmış tuş olurdu.
        const bool typing = ImGui::GetIO().WantTextInput && (m == WM_KEYDOWN || m == WM_CHAR);
        const bool find   = m == WM_KEYDOWN && w == 'F' && (GetKeyState(VK_CONTROL) & 0x8000);
        if (typing || find) return 0;
    }
    return CallWindowProcW(o_wndproc, h, m, w, l);
}

// =========================================================================
//  ImGui init (ilk frame'de bir kez)
// =========================================================================
static void init_imgui() {
    HDC dc = wglGetCurrentDC();
    g_hwnd = dc ? WindowFromDC(dc) : nullptr;
    if (!g_hwnd) g_hwnd = FindWindowA("SDL_app", nullptr);
    if (!g_hwnd) { core::log::err("init_imgui: HWND bulunamadı"); return; }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ui::init_style();
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplOpenGL2_Init();

    o_wndproc = (WNDPROC)SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)hk_wndproc);
    g_imgui_up = true;
    core::log::info("ImGui up, hwnd=%p", g_hwnd);
}

// =========================================================================
//  Hook — SDL_GL_SwapWindow yerine çağrılır
// =========================================================================
static void restore_slot() {
    DWORD old;
    if (!VirtualProtect(g_iat_slot, sizeof(void*), PAGE_READWRITE, &old)) return;
    *g_iat_slot = o_SwapWindow;
    VirtualProtect(g_iat_slot, sizeof(void*), old, &old);
}

static void shutdown_imgui() {
    if (!g_imgui_up) return;
    g_imgui_up = false;
    if (g_hwnd && o_wndproc)
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)o_wndproc);
    ImGui_ImplOpenGL2_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

static void __cdecl hk_swap(void* window) {
    if (g_unload) {
        restore_slot();
        shutdown_imgui();
        const Fn_SwapWindow next = o_SwapWindow;
        g_unloaded = true;
        next(window);
        return;
    }

    // Server-side spread patch (listen-server mp.dll yüklendiyse uygular).
    features::nospread::tick();

    if (!g_imgui_up) init_imgui();

    if (g_imgui_up) {
        ImGui_ImplOpenGL2_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        draw_esp();   // ← ESP önce (background draw list)
        ui::draw_menu(&g_menu_open);

        ImGui::Render();
        ui::animate_draw_data(ImGui::GetDrawData());
        ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
    }

    o_SwapWindow(window);
}

// =========================================================================
//  Install / Remove
// =========================================================================
bool install() {
    uintptr_t hw = (uintptr_t)GetModuleHandleA("hw.dll");
    if (!hw) { core::log::err("wgl::install: hw.dll yüklü değil"); return false; }

    g_iat_slot = reinterpret_cast<Fn_SwapWindow*>(hw + sdk::offsets::hw::RVA_IAT_SDL_GL_SwapWindow);

    // Double-inject koruması
    if (*g_iat_slot == hk_swap) {
        core::log::info("wgl::install: already hooked, skip");
        return true;
    }

    o_SwapWindow = *g_iat_slot;

    DWORD old;
    if (!VirtualProtect(g_iat_slot, sizeof(void*), PAGE_READWRITE, &old)) {
        core::log::err("wgl::install: VirtualProtect başarısız");
        return false;
    }
    *g_iat_slot = hk_swap;
    VirtualProtect(g_iat_slot, sizeof(void*), old, &old);

    core::log::info("SDL_GL_SwapWindow IAT hooked (slot=%p orig=%p)", g_iat_slot, o_SwapWindow);
    return true;
}

void remove() {
    if (!g_iat_slot || !o_SwapWindow) return;
    g_unload = true;
    for (int i = 0; i < 200 && !g_unloaded; ++i) Sleep(10);
    // Oyun 2 sn'dir kare çizmiyor: slot'u buradan geri al. ImGui'ye başka
    // thread'den dokunulmaz, yalnız pencere yordamı geri verilir.
    if (!g_unloaded) {
        restore_slot();
        if (g_hwnd && o_wndproc)
            SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)o_wndproc);
    }
}

} // namespace hooks::wgl
